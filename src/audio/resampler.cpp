#include "audio/resampler.hpp"

#include "math/float_arrays.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace tegu {

namespace {

// As swresample's default filter has them: the cutoff below the lower Nyquist rate, and the Kaiser
// window's beta
constexpr double sinc_cutoff = 0.97;
constexpr double kaiser_beta = 9;

// Table entries for each zero crossing of the sinc. Between them, the filter interpolates linearly.
constexpr int table_steps = 1024;

// Phases of the bank between two input frames, as many as swresample's filter bank has by default,
// and the output frames a new cutoff has to hold for before the bank follows it
constexpr int bank_phases = 1024;
constexpr int bank_after = 256;

// The filters' taps come in groups of this many, as the dot products take them, with zeros at the end
constexpr int tap_group = 8;

// Silence the planes keep after the input, which a group of taps may read past it
constexpr size_t plane_slack = tap_group;

// Input frames before the oldest one a filter reads, past which the planes move down
constexpr size_t compact_after = 4096;

// The sinc times the Kaiser window, at x zero crossings from the center
double windowed_sinc(double x, int zero_crossings) {
	double sinc = x == 0 ? 1 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
	double t = x / zero_crossings;
	return sinc * std::cyl_bessel_i(0.0, kaiser_beta * std::sqrt(std::max(0.0, 1 - t * t))) / std::cyl_bessel_i(0.0, kaiser_beta);
}

}

resampler::resampler(resampler_kind kind, int channels, int zero_crossings)
	: m_kind(kind), m_channels(std::max(channels, 1)), m_zero_crossings(std::clamp(zero_crossings, min_zero_crossings, max_zero_crossings)), m_planes(size_t(m_channels)) {
	if (m_kind == resampler_kind::sinc) {
		// One entry past the last zero crossing, so interpolation up to it reads a 0
		int entries = m_zero_crossings * table_steps;
		m_table.resize(size_t(entries) + 2);
		for (int i = 0; i <= entries; i++)
			m_table[size_t(i)] = i % table_steps == 0 && i > 0 ? 0.0f : float(windowed_sinc(double(i) / table_steps, m_zero_crossings));
	}
	reset();
}

void resampler::set_ratio(double ratio) {
	if (!(ratio > 0 && std::isfinite(ratio)) || (ratio == m_ratio && m_input_rate == 0))
		return;
	restart_steps();
	m_ratio = ratio;
	m_input_rate = 0;
	m_output_rate = 0;
}

void resampler::set_rates(int input_rate, int output_rate) {
	if (input_rate <= 0 || output_rate <= 0 || (input_rate == m_input_rate && output_rate == m_output_rate))
		return;
	restart_steps();
	m_ratio = double(input_rate) / output_rate;
	m_input_rate = input_rate;
	m_output_rate = output_rate;
}

void resampler::restart_steps() {
	m_start = m_position;
	m_steps = 0;
}

void resampler::update_position() {
	if (m_input_rate == 0) {
		m_position = m_start + double(m_steps) * m_ratio;
		return;
	}
	int64_t input = m_steps * m_input_rate;
	m_position = m_start + double(input / m_output_rate) + double(input % m_output_rate) / double(m_output_rate);
}

double resampler::cutoff(double ratio) const {
	return std::min(1.0, sinc_cutoff / ratio);
}

int resampler::reach(double ratio) const {
	switch (m_kind) {
	case resampler_kind::sinc:
		return int(std::ceil(m_zero_crossings / cutoff(ratio)));
	case resampler_kind::cubic:
		return 2;
	default:
		return 1;
	}
}

void resampler::reset() {
	for (std::vector<float>& plane : m_planes)
		plane.clear();
	m_size = 0;
	m_position = 0;
	m_start = 0;
	m_steps = 0;
	m_history = 0;
}

double resampler::latency() const {
	return m_size > 0 ? double(m_size) - m_position : 0;
}

void resampler::append(const float* input, size_t frames) {
	// The first input comes after silence for the filter to read before it
	if (m_size == 0) {
		m_history = reach(m_ratio) + reach(m_ratio) / 4 + tap_group;
		m_size = size_t(m_history);
		m_position = double(m_history);
		restart_steps();
	}
	size_t channels = size_t(m_channels);
	if (channels == 2) {
		m_planes[0].resize(m_size + frames + plane_slack);
		m_planes[1].resize(m_size + frames + plane_slack);
		deinterleave_stereo(input, m_planes[0].data() + m_size, m_planes[1].data() + m_size, frames);
	} else {
		for (size_t c = 0; c < channels; c++) {
			std::vector<float>& plane = m_planes[c];
			plane.resize(m_size + frames + plane_slack);
			float* to = plane.data() + m_size;
			for (size_t i = 0; i < frames; i++)
				to[i] = input[i * channels + c];
		}
	}
	m_size += frames;
}

void resampler::compact() {
	double keep_from = std::floor(m_position) - m_history;
	if (keep_from < double(compact_after))
		return;
	auto drop = size_t(keep_from);
	for (std::vector<float>& plane : m_planes)
		plane.erase(plane.begin(), plane.begin() + std::ptrdiff_t(drop));
	m_size -= drop;
	m_start -= double(drop);

	// Whole cycles of the rates move into the start, so the steps times the rate stay small
	if (m_input_rate != 0 && m_steps >= m_output_rate) {
		int64_t cycles = m_steps / m_output_rate;
		m_start += double(cycles * m_input_rate);
		m_steps -= cycles * m_output_rate;
	}
	update_position();
}

void resampler::process(const float* input, size_t frames, std::vector<float>& out) {
	if (frames == 0)
		return;
	append(input, frames);
	produce(out, double(m_size));
	compact();
}

void resampler::flush(std::vector<float>& out) {
	if (m_size == 0)
		return;
	double end = double(m_size);
	size_t padding = size_t(reach(m_ratio)) + plane_slack;
	for (std::vector<float>& plane : m_planes)
		plane.resize(m_size + padding + plane_slack, 0.0f);
	m_size += padding;
	produce(out, end);
	reset();
}

void resampler::produce(std::vector<float>& out, double end) {
	int half = reach(m_ratio);
	double f = cutoff(m_ratio);
	m_history = std::max(m_history, half + half / 4 + tap_group);

	// The taps reach back past what the planes kept only after the ratio rose, into input that counts
	// as silence
	auto first = ptrdiff_t(std::floor(m_position)) - half + 1;
	if (first < 0) {
		auto missing = size_t(-first);
		for (std::vector<float>& plane : m_planes)
			plane.insert(plane.begin(), missing, 0.0f);
		m_size += missing;
		m_start += double(missing);
		update_position();
		end += double(missing);
	}

	// Each output frame needs the input up to half frames past its position, and comes before the end
	double limit = std::min(double(m_size) - half, end);
	if (!(m_position < limit))
		return;
	auto expected = size_t(std::ceil((limit - m_position) / m_ratio)) + 1;
	size_t at = out.size();
	auto channels = size_t(m_channels);
	out.resize(at + expected * channels);
	float* dst = out.data() + at;
	size_t made = 0;

	auto next_pos = [&](int64_t steps) -> double {
		if (m_input_rate == 0)
			return m_start + double(steps) * m_ratio;
		int64_t input = steps * m_input_rate;
		return m_start + double(input / m_output_rate) + double(input % m_output_rate) / double(m_output_rate);
	};

	// Fast hoisted loops for steady-state resampling without per-sample mode dispatch or weight
	// buffer round-trips
	if (m_kind == resampler_kind::sinc && f == m_bank_cutoff) {
		auto taps = size_t(2 * half);
		size_t padded = (taps + tap_group - 1) / tap_group * tap_group;
		const float* bank = m_bank.data();
		const float* delta = m_bank_delta.data();
		int64_t steps = m_steps;
		double pos = m_position;

		if (channels == 2) {
			const float* p0 = m_planes[0].data();
			const float* p1 = m_planes[1].data();
			while (pos < limit && made < expected) {
				auto n = ptrdiff_t(pos);
				double frac = pos - double(n);
				if (m_ratio == 1 && frac == 0) {
					dst[0] = p0[n];
					dst[1] = p1[n];
				} else {
					ptrdiff_t tap_start = n - half + 1;
					double phase = frac * bank_phases;
					auto p = std::min(size_t(phase), size_t(bank_phases - 1));
					auto t = float(phase - double(p));
					const float* low = bank + p * padded;
					if (t == 0.0f)
						dot_product_2ch(low, p0 + tap_start, p1 + tap_start, padded, dst[0], dst[1]);
					else
						dot_product_interp_2ch(low, delta + p * padded, t, p0 + tap_start, p1 + tap_start, padded, dst[0], dst[1]);
				}
				dst += 2;
				made++;
				pos = next_pos(++steps);
			}
		} else if (channels == 1) {
			const float* p0 = m_planes[0].data();
			while (pos < limit && made < expected) {
				auto n = ptrdiff_t(pos);
				double frac = pos - double(n);
				if (m_ratio == 1 && frac == 0) {
					dst[0] = p0[n];
				} else {
					ptrdiff_t tap_start = n - half + 1;
					double phase = frac * bank_phases;
					auto p = std::min(size_t(phase), size_t(bank_phases - 1));
					auto t = float(phase - double(p));
					const float* low = bank + p * padded;
					dst[0] = t == 0.0f
						? dot_product(low, p0 + tap_start, padded)
						: dot_product_interp_1ch(low, delta + p * padded, t, p0 + tap_start, padded);
				}
				dst++;
				made++;
				pos = next_pos(++steps);
			}
		} else {
			m_weights.resize(padded);
			float* weights = m_weights.data();
			while (pos < limit && made < expected) {
				auto n = ptrdiff_t(pos);
				double frac = pos - double(n);
				if (m_ratio == 1 && frac == 0) {
					for (size_t c = 0; c < channels; c++)
						dst[c] = m_planes[c][size_t(n)];
				} else {
					ptrdiff_t tap_start = n - half + 1;
					double phase = frac * bank_phases;
					auto p = std::min(size_t(phase), size_t(bank_phases - 1));
					auto t = float(phase - double(p));
					const float* low = bank + p * padded;
					const float* w = low;
					if (t != 0.0f) {
						interpolate_delta(low, delta + p * padded, t, weights, padded);
						w = weights;
					}
					for (size_t c = 0; c < channels; c++)
						dst[c] = dot_product(w, m_planes[c].data() + tap_start, padded);
				}
				dst += channels;
				made++;
				pos = next_pos(++steps);
			}
		}
		m_steps = steps;
		m_position = pos;
	} else if (m_kind == resampler_kind::cubic && channels == 2) {
		const float* p0 = m_planes[0].data();
		const float* p1 = m_planes[1].data();
		int64_t steps = m_steps;
		double pos = m_position;
		while (pos < limit && made < expected) {
			auto n = ptrdiff_t(pos);
			auto t = float(pos - double(n));
			const float* x0 = p0 + n;
			const float* x1 = p1 + n;
			float c0 = x0[0];
			float c1 = 0.5f * (x0[1] - x0[-1]);
			float c2 = x0[-1] - 2.5f * x0[0] + 2.0f * x0[1] - 0.5f * x0[2];
			float c3 = 0.5f * (x0[2] - x0[-1]) + 1.5f * (x0[0] - x0[1]);
			dst[0] = ((c3 * t + c2) * t + c1) * t + c0;

			float d0 = x1[0];
			float d1 = 0.5f * (x1[1] - x1[-1]);
			float d2 = x1[-1] - 2.5f * x1[0] + 2.0f * x1[1] - 0.5f * x1[2];
			float d3 = 0.5f * (x1[2] - x1[-1]) + 1.5f * (x1[0] - x1[1]);
			dst[1] = ((d3 * t + d2) * t + d1) * t + d0;
			dst += 2;
			made++;
			pos = next_pos(++steps);
		}
		m_steps = steps;
		m_position = pos;
	} else if (m_kind == resampler_kind::linear && channels == 2) {
		const float* p0 = m_planes[0].data();
		const float* p1 = m_planes[1].data();
		int64_t steps = m_steps;
		double pos = m_position;
		while (pos < limit && made < expected) {
			auto n = ptrdiff_t(pos);
			auto t = float(pos - double(n));
			dst[0] = p0[n] + t * (p0[n + 1] - p0[n]);
			dst[1] = p1[n] + t * (p1[n + 1] - p1[n]);
			dst += 2;
			made++;
			pos = next_pos(++steps);
		}
		m_steps = steps;
		m_position = pos;
	} else if (m_kind == resampler_kind::nearest && channels == 2) {
		const float* p0 = m_planes[0].data();
		const float* p1 = m_planes[1].data();
		int64_t steps = m_steps;
		double pos = m_position;
		while (pos < limit && made < expected) {
			auto i = ptrdiff_t(pos + 0.5);
			dst[0] = p0[i];
			dst[1] = p1[i];
			dst += 2;
			made++;
			pos = next_pos(++steps);
		}
		m_steps = steps;
		m_position = pos;
	} else {
		while (m_position < limit && made < expected) {
			output_frame(dst + made * channels, f, half);
			made++;
		}
	}
	out.resize(at + made * channels);
}

void resampler::output_frame(float* result, double f, int half) {
	auto n = ptrdiff_t(std::floor(m_position));
	double frac = m_position - double(n);

	switch (m_kind) {
	case resampler_kind::nearest: {
		ptrdiff_t i = frac < 0.5 ? n : n + 1;
		for (int c = 0; c < m_channels; c++)
			result[c] = m_planes[size_t(c)][size_t(i)];
		break;
	}
	case resampler_kind::linear: {
		auto t = float(frac);
		for (int c = 0; c < m_channels; c++) {
			const float* x = m_planes[size_t(c)].data() + n;
			result[c] = x[0] + t * (x[1] - x[0]);
		}
		break;
	}
	case resampler_kind::cubic: {
		// Niemitalo's 4-point, 3rd-order Hermite in its x-form
		auto t = float(frac);
		for (int c = 0; c < m_channels; c++) {
			const float* x = m_planes[size_t(c)].data() + n;
			float c0 = x[0];
			float c1 = 0.5f * (x[1] - x[-1]);
			float c2 = x[-1] - 2.5f * x[0] + 2 * x[1] - 0.5f * x[2];
			float c3 = 0.5f * (x[2] - x[-1]) + 1.5f * (x[0] - x[1]);
			result[c] = ((c3 * t + c2) * t + c1) * t + c0;
		}
		break;
	}
	case resampler_kind::sinc: {
		// At the input's rate and on an input frame, the sinc is 0 at every other frame
		if (m_ratio == 1 && frac == 0) {
			for (int c = 0; c < m_channels; c++)
				result[c] = m_planes[size_t(c)][size_t(n)];
			break;
		}

		// The taps from half frames before the position to half frames after it
		ptrdiff_t first = n - half + 1;
		auto taps = size_t(2 * half);

		// The weights from the bank at a cutoff that held, and else from the table
		if (f != m_bank_cutoff) {
			if (f == m_pending_cutoff) {
				if (++m_pending_outputs >= bank_after)
					build_bank(f, half);
			} else {
				m_pending_cutoff = f;
				m_pending_outputs = 1;
			}
		}
		size_t padded = (taps + tap_group - 1) / tap_group * tap_group;
		if (f == m_bank_cutoff) {
			double phase = frac * bank_phases;
			auto p = std::min(size_t(phase), size_t(bank_phases - 1));
			auto t = float(phase - double(p));
			const float* low = m_bank.data() + p * padded;
			const float* high = low + padded;
			m_weights.resize(padded);
			interpolate(low, high, t, m_weights.data(), padded);
		} else {
			sinc_weights(frac, f, half, taps);
		}

		for (int c = 0; c < m_channels; c++)
			result[c] = dot_product(m_weights.data(), m_planes[size_t(c)].data() + first, padded);
		break;
	}
	}
	m_steps++;
	update_position();
}

void resampler::sinc_weights(double frac, double cutoff, int half, size_t taps) {
	size_t padded = (taps + tap_group - 1) / tap_group * tap_group;
	m_weights.assign(padded, 0.0f);
	double scale = cutoff * table_steps;
	auto last_entry = double(m_zero_crossings * table_steps);
	double sum = 0;
	for (size_t k = 0; k < taps; k++) {
		// Tap k is this many frames before the position
		double x = std::fabs(frac + double(half - 1) - double(k)) * scale;
		if (x >= last_entry)
			continue;
		auto i = size_t(x);
		double w = m_table[i] + (double(m_table[i + 1]) - m_table[i]) * (x - double(i));
		m_weights[k] = float(w);
		sum += w;
	}

	// Each set of weights adds up to 1, so silence's offset and a steady level stay as they are
	if (sum != 0) {
		for (size_t k = 0; k < taps; k++)
			m_weights[k] = float(m_weights[k] / sum);
	}
}

void resampler::build_bank(double cutoff, int half) {
	auto taps = size_t(2 * half);
	size_t padded = (taps + tap_group - 1) / tap_group * tap_group;
	m_bank.resize(size_t(bank_phases + 1) * padded);
	for (int p = 0; p <= bank_phases; p++) {
		sinc_weights(double(p) / bank_phases, cutoff, half, taps);
		std::copy(m_weights.begin(), m_weights.end(), m_bank.begin() + std::ptrdiff_t(size_t(p) * padded));
	}
	m_bank_delta.resize(size_t(bank_phases) * padded);
	for (size_t p = 0; p < size_t(bank_phases); p++) {
		const float* low = m_bank.data() + p * padded;
		const float* high = low + padded;
		float* delta = m_bank_delta.data() + p * padded;
		for (size_t k = 0; k < padded; k++)
			delta[k] = high[k] - low[k];
	}
	m_bank_cutoff = cutoff;
}

}
