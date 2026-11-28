#pragma once

#include "audio/biquad.hpp"
#include "audio/speaker_layout.hpp"

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace tegu {

// How loud the channels a downmix moves to other speakers come out there, as factors on their
// samples. The defaults are swresample's.
struct downmix_levels {
	double center = 0.70710678118654752;   // the front center, into the front left and right
	double surround = 0.70710678118654752; // the surround channels, into the front or the other surround speakers
	double height = 0.70710678118654752;   // the height channels, into the speakers below them
	double lfe = 0;                        // the low frequency channel, into the front speakers

	bool operator==(const downmix_levels&) const = default;
};

// How stereo audio expands onto surround speakers
enum class upmix_mode {
	off,    // leave extra speakers silent
	copy,   // play the front channels on the surround speakers and the center
	matrix, // passive Dolby Surround decoder (sum to center, delayed band-limited difference to surround)
};

// Settings that shape the channel mix from the file's speakers to the output's
struct mix_options {
	downmix_levels levels;
	bool prevent_clipping = false; // scale the mix so no speaker's weights sum to more than 1
	upmix_mode upmix = upmix_mode::off;
	int balance = 0; // -100 (left) to 100 (right)
	bool mono = false; // mix every channel into each positioned full-range speaker
	bool bass_to_lfe = false; // a subwoofer crossover after the mix adds the other speakers' bass to the LFE

	bool operator==(const mix_options&) const = default;
};

// Published passive Dolby Surround decoder parameters (Dolby Laboratories / Dolby Surround spec):
// 20 ms Haas-effect delay and 100 Hz - 7 kHz band-limiting on the extracted surround channel.
inline constexpr double matrix_surround_delay_seconds = 0.020;
inline constexpr double matrix_surround_highpass_hz = 100.0;
inline constexpr double matrix_surround_lowpass_hz = 7000.0;

// The decibels the options offer for a level, as AC-3's mix levels name them, where each 6 dB halves
// the factor, so -3 dB is the square root of 1/2. A level may also be off, a factor of 0.
inline constexpr double downmix_level_steps[] = {0, -1.5, -3, -4.5, -6, -9};

// The factor of the decibels in those terms, and back. A factor of 0 has no decibels.
double downmix_factor(double decibels);
double downmix_decibels(double factor);

// The gain on left and right speakers for a balance in [-100, 100], attenuating the opposite side
std::pair<double, double> balance_gains(int balance);

// The upmix mode that actually applies to the input and output layouts. Files with the downmix
// layout get matrix decoding whenever upmix isn't off; binaural and non-stereo inputs don't upmix.
upmix_mode effective_upmix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, upmix_mode mode, bool to_mono);

// Which downmix levels can change a mix into the output, for some file: a level counts when a channel
// of some named layout folds into the output's speakers at that level
struct levels_in_use {
	bool center = false;
	bool surround = false;
	bool height = false;
	bool lfe = false;
};
levels_in_use downmix_levels_in_use(std::span<const tegu_speaker> output, bool to_mono);

// The factor on each input channel's samples in each output channel, row by row for the output
// channels. A channel of the input goes to the output channel of its speaker, or else mixes into the
// speakers nearest to it. A channel of unknown position stays silent.
std::vector<double> mix_matrix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const mix_options& options = {});

// Mixes interleaved audio of the input's speakers into the output's. With matrix upmix and a sample
// rate, the surround channel is band-limited (100 Hz - 7 kHz) and delayed by 20 ms.
class channel_mix {
public:
	channel_mix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const mix_options& options = {}, int sample_rate = 0);

	int input_channels() const { return m_inputs; }
	int output_channels() const { return m_outputs; }

	// Writes frames of the output's channels from frames of the input's
	void apply(const float* input, size_t frames, float* output);

	// Clears stateful filters and delay lines, such as after a seek
	void reset();

private:
	struct surround_target {
		size_t channel;
		float gain;
	};

	int m_inputs;
	int m_outputs;
	std::vector<float> m_matrix;
	bool m_identity = false;   // output is an exact copy of input
	bool m_copies = false;     // each output channel is one input channel at full level
	std::vector<int> m_source; // with m_copies, the input channel of each output channel, or -1

	// State for the passive matrix decoder's surround path
	bool m_matrix_surround = false;
	size_t m_left_in = 0;
	size_t m_right_in = 1;
	std::vector<surround_target> m_surround_targets;
	biquad m_surround_hp;
	biquad m_surround_lp;
	bool m_use_hp = false;
	bool m_use_lp = false;
	std::vector<float> m_delay_ring;
	size_t m_delay_pos = 0;
};

}
