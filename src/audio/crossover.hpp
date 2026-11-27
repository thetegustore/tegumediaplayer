#pragma once

#include "audio/biquad.hpp"
#include "audio/speaker_layout.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace tegu {

// The subwoofer crossover frequencies the options offer, in Hz. 0 turns the crossover off.
inline constexpr int crossover_steps[] = {40, 50, 60, 70, 80, 90, 100, 110, 120, 150, 200};
inline constexpr int min_crossover_hz = crossover_steps[0];
inline constexpr int max_crossover_hz = crossover_steps[std::size(crossover_steps) - 1];

// Fourth-order Linkwitz-Riley (LR4) crossover for one channel: two cascaded second-order
// Butterworth sections for each band. Both bands are -6 dB at the crossover frequency and stay in
// phase, so their sum has a flat magnitude response at every frequency.
class lr4_crossover {
public:
	lr4_crossover(double cutoff_hz, double sample_rate);

	void split(double sample, double& low, double& high);
	void reset();

private:
	std::array<biquad, 2> m_low;
	std::array<biquad, 2> m_high;
};

// Receiver-style bass management for interleaved speaker audio. Moves bass below the crossover
// frequency from all positioned non-LFE speakers into the LFE channel(s) through a fourth-order
// Linkwitz-Riley crossover, and phase-aligns existing LFE audio with the matching all-pass filter.
// Does nothing when the layout has no LFE speaker or the cutoff is off or out of range.
class subwoofer_crossover {
public:
	subwoofer_crossover(std::span<const tegu_speaker> speakers, int sample_rate, double cutoff_hz);

	bool active() const { return m_active; }
	void process(float* samples, size_t frames);
	void reset();

private:
	struct main_channel {
		size_t index;
		std::array<biquad, 2> high;
	};
	struct lfe_channel {
		size_t index;
		biquad allpass;
	};

	size_t m_channels = 0;
	bool m_active = false;
	std::vector<main_channel> m_mains;
	std::vector<lfe_channel> m_lfes;
	std::array<biquad, 2> m_low;
};

}
