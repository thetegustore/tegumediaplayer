#pragma once

#include "audio/convolver.hpp"
#include "audio/speaker_layout.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct MYSOFA_HRTF;
struct MYSOFA_LOOKUP;
struct MYSOFA_NEIGHBORHOOD;

namespace tegu {

// Whether headphone virtualization renders the layout: one with a speaker other than front left,
// front right and front center, not counting LFE. Mono, stereo and matrix-encoded downmix stereo play
// as they are, with crossfeed for stereo.
bool is_surround_layout(std::span<const tegu_speaker> speakers);

// An HRTF set from the bundled SOFA file or a user's, kept at the rate it was measured at. Its impulse responses are equalized to the diffuse field: their power averaged over every
// direction and both ears is flat. The ear canal's resonance and the measurement's speaker then
// don't color the sound, and a sound from all around keeps its level.
class hrtf_set {
public:
	~hrtf_set();

	hrtf_set(const hrtf_set&) = delete;
	hrtf_set& operator=(const hrtf_set&) = delete;

	// The bundled set. On failure returns null and fills error.
	static std::unique_ptr<hrtf_set> load_default(std::string& error);

	// An AES69 SOFA file. On failure returns null and fills error.
	static std::unique_ptr<hrtf_set> load_file(const std::filesystem::path& path, std::string& error);
	static std::unique_ptr<hrtf_set> load_memory(std::span<const uint8_t> data, std::string& error);

	// Whether the file is a SOFA file the player can use. On failure fills error.
	static bool validate_file(const std::filesystem::path& path, std::string& error);

	// The rate of the measurements, in Hz
	int sample_rate() const { return m_sample_rate; }

	// The directions of the measurements, as unit Cartesian {x, y, z}
	std::vector<std::array<float, 3>> measured_directions() const;

	// The left and right impulse responses for a direction at the sample rate, equalized, with the
	// set's delays between the ears in them
	stereo_ir get_hrir(direction dir, int sample_rate) const;

	// Same, for a unit Cartesian direction (x = front, y = left, z = up)
	stereo_ir get_hrir_cartesian(float x, float y, float z, int sample_rate) const;

	// The responses for each of the unit Cartesian directions, as {x, y, z}, which makes them faster
	// than one at a time
	std::vector<stereo_ir> get_hrirs_cartesian(std::span<const std::array<float, 3>> points, int sample_rate) const;

private:
	hrtf_set() = default;

	MYSOFA_HRTF* m_hrtf = nullptr;
	MYSOFA_LOOKUP* m_lookup = nullptr;
	MYSOFA_NEIGHBORHOOD* m_neighborhood = nullptr;
	int m_sample_rate = 0;
	std::vector<float> m_equalizer_spectrum; // of the minimum-phase equalizer, at m_sample_rate, in pffft's ordered layout
	size_t m_equalizer_length = 0;           // of its impulse response
};

// Virtualizes a multichannel speaker layout to stereo headphones through an HRTF set and
// uniformly partitioned FFT convolution, at the sample rate.
class hrtf_virtualizer {
public:
	// lfe_gain is the flat gain applied to LFE channels into both ears (default -3 dB)
	hrtf_virtualizer(std::span<const tegu_speaker> speakers, const hrtf_set& hrtf, int sample_rate, float lfe_gain = 0.70710678f);

	size_t input_channels() const { return m_convolver.input_channels(); }
	size_t filter_length() const { return m_convolver.filter_length(); }
	size_t latency() const { return m_convolver.latency(); }

	void process(const float* input, size_t frames, std::vector<float>& out) { m_convolver.process(input, frames, out); }
	void flush(std::vector<float>& out) { m_convolver.flush(out); }
	void reset() { m_convolver.reset(); }

private:
	static std::vector<stereo_ir> build_filters(std::span<const tegu_speaker> speakers, const hrtf_set& hrtf, int sample_rate, float lfe_gain);

	partitioned_convolver m_convolver;
};

}
