#pragma once

#include "audio/speaker_layout.hpp"

#include <cstddef>
#include <span>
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

// The decibels the options offer for a level, as AC-3's mix levels name them, where each 6 dB halves
// the factor, so -3 dB is the square root of 1/2. A level may also be off, a factor of 0.
inline constexpr double downmix_level_steps[] = {0, -1.5, -3, -4.5, -6, -9};

// The factor of the decibels in those terms, and back. A factor of 0 has no decibels.
double downmix_factor(double decibels);
double downmix_decibels(double factor);

// The factor on each input channel's samples in each output channel, row by row for the output
// channels. A channel of the input goes to the output channel of its speaker, or else mixes into the
// speakers nearest to it. A channel of unknown position stays silent.
std::vector<double> mix_matrix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const downmix_levels& levels);

// Mixes interleaved audio of the input's speakers into the output's
class channel_mix {
public:
	channel_mix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const downmix_levels& levels);

	int input_channels() const { return m_inputs; }
	int output_channels() const { return m_outputs; }

	// Writes frames of the output's channels from frames of the input's
	void apply(const float* input, size_t frames, float* output) const;

private:
	int m_inputs;
	int m_outputs;
	std::vector<float> m_matrix;
	bool m_copies = false; // each output channel is one input channel at full level
	std::vector<int> m_source; // with m_copies, the input channel of each output channel, or -1
};

}
