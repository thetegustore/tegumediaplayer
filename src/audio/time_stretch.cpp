#include "audio/time_stretch.hpp"

#include "audio/real_fft.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace tegu {

namespace {

// atempo's window is a power of two of at least 1/24 of a second, and its search reaches half a
// window either way
size_t window_frames(int sample_rate) {
	return std::bit_ceil(std::max<size_t>(64, size_t(std::max(sample_rate, 1) / 24)));
}

}

time_stretch::time_stretch(int channels, int sample_rate)
	: m_channels(size_t(std::max(channels, 1))),
	  m_window(window_frames(sample_rate)),
	  m_hop(m_window / 2),
	  m_search(m_window / 2),
	  m_fft(std::make_unique<real_fft>(std::bit_ceil(2 * m_search + 2 * m_hop))) {
	// A periodic Hann window, whose halves add up to 1 where windows overlap by half
	m_hann.resize(m_window);
	for (size_t i = 0; i < m_window; i++)
		m_hann[i] = float(0.5 - 0.5 * std::cos(2 * std::numbers::pi * double(i) / double(m_window)));
	m_previous = -int64_t(m_hop);
	size_t n = m_fft->size();
	m_reference.resize(n);
	m_candidates.resize(n);
	m_reference_spectrum.resize(n);
	m_candidates_spectrum.resize(n);
}

time_stretch::~time_stretch() = default;

void time_stretch::process(const float* input, size_t frames, double speed, std::vector<float>& out) {
	if (speed > 0 && std::isfinite(speed))
		m_speed = speed;
	m_input.insert(m_input.end(), input, input + frames * m_channels);
	step(out);
}

bool time_stretch::step(std::vector<float>& out) {
	auto hop = int64_t(m_hop);

	// Where the speed gives the input that went on from the last window, the window starts there
	// without a search, as at speed 1. Before the first window, the last one would have started a hop
	// before the input, so the output starts as the input does.
	// The hop also waits for the input it stands for, which is more than a hop above speed 1
	auto nominal = int64_t(std::llround(m_nominal));
	auto covered = int64_t(std::ceil(m_nominal + double(m_hop) * m_speed));
	int64_t continuation = m_previous + hop;
	int64_t start = nominal;
	if (nominal == continuation) {
		if (input_end() < std::max(nominal + hop, covered))
			return false;
	} else {
		int64_t lowest = std::max(nominal - int64_t(m_search), m_input_start);
		int64_t highest = nominal + int64_t(m_search);
		if (input_end() < std::max({highest + hop, continuation + hop, covered}))
			return false;
		start = best_start(continuation, lowest, highest);
	}

	// The last window's second half and the new window's first half overlap in this hop. A window
	// that starts where the last one went on overlaps the same input, whose weights add up to 1.
	size_t at = out.size();
	const float* last = frame_at(continuation);
	const float* next = frame_at(start);
	if (start == continuation) {
		out.insert(out.end(), next, next + m_hop * m_channels);
	} else {
		out.resize(at + m_hop * m_channels);
		for (size_t i = 0; i < m_hop * m_channels; i++) {
			size_t frame = i / m_channels;
			out[at + i] = last[i] * m_hann[m_hop + frame] + next[i] * m_hann[frame];
		}
	}
	m_previous = start;
	m_nominal += double(m_hop) * m_speed;

	// The input the next window may still read stays
	int64_t keep = std::min(m_previous + hop, int64_t(std::llround(m_nominal)) - int64_t(m_search));
	if (keep > m_input_start) {
		m_input.erase(m_input.begin(), m_input.begin() + std::ptrdiff_t(size_t(keep - m_input_start) * m_channels));
		m_input_start = keep;
	}
	return true;
}

int64_t time_stretch::best_start(int64_t continuation, int64_t lowest, int64_t highest) {
	// The cross-correlation of the hop that went on from the last window with every candidate, by
	// FFT, on the sum of the channels so every channel keeps its timing
	auto candidates = size_t(highest - lowest);
	std::fill(m_reference.begin(), m_reference.end(), 0.0f);
	std::fill(m_candidates.begin(), m_candidates.end(), 0.0f);
	mono(continuation, m_hop, m_reference.data());
	mono(lowest, candidates + m_hop, m_candidates.data());
	m_fft->forward(m_reference.data(), m_reference_spectrum.data());
	m_fft->forward(m_candidates.data(), m_candidates_spectrum.data());

	// The candidates' spectrum times the reference's conjugate, in pffft's ordered layout
	float* c = m_candidates_spectrum.data();
	const float* r = m_reference_spectrum.data();
	c[0] *= r[0];
	c[1] *= r[1];
	for (size_t i = 2; i < m_fft->size(); i += 2) {
		float re = c[i] * r[i] + c[i + 1] * r[i + 1];
		float im = c[i + 1] * r[i] - c[i] * r[i + 1];
		c[i] = re;
		c[i + 1] = im;
	}
	m_fft->backward(m_candidates_spectrum.data(), m_candidates.data());

	auto best = std::max_element(m_candidates.begin(), m_candidates.begin() + std::ptrdiff_t(candidates + 1));
	return lowest + (best - m_candidates.begin());
}

void time_stretch::mono(int64_t position, size_t frames, float* out) const {
	const float* from = frame_at(position);
	for (size_t i = 0; i < frames; i++) {
		float sum = 0;
		for (size_t c = 0; c < m_channels; c++)
			sum += from[i * m_channels + c];
		out[i] = sum;
	}
}

void time_stretch::flush(std::vector<float>& out) {
	// The output the input accounts for at the last speed, made with silence after the input
	auto wanted = size_t(std::max<int64_t>(0, std::llround(latency() / m_speed)));
	size_t at = out.size();
	size_t silence = (size_t(std::ceil(double(m_hop) * m_speed)) + m_search + m_hop) * m_channels;
	while ((out.size() - at) / m_channels < wanted) {
		if (!step(out))
			m_input.insert(m_input.end(), silence, 0.0f);
	}
	out.resize(at + wanted * m_channels);
	reset();
}

void time_stretch::reset() {
	m_input.clear();
	m_input_start = 0;
	m_previous = -int64_t(m_hop);
	m_nominal = 0;
}

double time_stretch::latency() const {
	return double(input_end()) - m_nominal;
}

}
