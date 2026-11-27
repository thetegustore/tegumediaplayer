#pragma once

#include "audio/resampler.hpp"
#include "ffmpeg/ffmpeg.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <vector>

namespace tegu::test {

// How well a resampler keeps sine tones it should keep and removes those it shouldn't, measured the
// same way for the player's resampler and for swresample, which the tests and the benchmark compare.
// Every level is in dB relative to the input tone, so less is better for each.
struct resampling_quality {
	double ripple = 0;   // the largest gain or loss of a tone in the passband
	double stopband = -999; // the loudest that a tone above the output's Nyquist rate comes out, folded back
	double noise = -999; // the loudest the output strays from a sine of the passband tone's frequency
};

// A function from mono input to all of its output, as a resampler gives it with a flush at the end
using resample_function = std::function<std::vector<float>(const std::vector<float>& input)>;

inline std::vector<float> sine(size_t frames, double cycles_per_sample, double amplitude) {
	std::vector<float> samples(frames);
	for (size_t i = 0; i < frames; i++)
		samples[i] = float(amplitude * std::sin(2 * std::numbers::pi * cycles_per_sample * double(i)));
	return samples;
}

// The amplitude of the sine of the frequency that fits the middle half of the samples best by least
// squares, and the RMS of what remains
struct sine_fit {
	double amplitude = 0;
	double residual = 0;
};

inline sine_fit fit_sine(const std::vector<float>& samples, double cycles_per_sample) {
	size_t from = samples.size() / 4;
	size_t to = samples.size() - samples.size() / 4;
	double cc = 0, cs = 0, ss = 0, xc = 0, xs = 0;
	double w = 2 * std::numbers::pi * cycles_per_sample;
	for (size_t i = from; i < to; i++) {
		double c = std::cos(w * double(i)), s = std::sin(w * double(i)), x = samples[i];
		cc += c * c, cs += c * s, ss += s * s, xc += x * c, xs += x * s;
	}
	double det = cc * ss - cs * cs;
	double a = det != 0 ? (xc * ss - xs * cs) / det : 0;
	double b = det != 0 ? (xs * cc - xc * cs) / det : 0;
	double rest = 0;
	for (size_t i = from; i < to; i++) {
		double r = samples[i] - a * std::cos(w * double(i)) - b * std::sin(w * double(i));
		rest += r * r;
	}
	return {std::hypot(a, b), std::sqrt(rest / double(std::max<size_t>(to - from, 1)))};
}

inline double decibels(double ratio) {
	return 20 * std::log10(std::max(ratio, 1e-15));
}

// The quality of a resampler from the input rate to the output rate, where a playing speed other than
// 1 is part of the input rate
inline resampling_quality measure_resampling(const resample_function& resample, double in_rate, double out_rate) {
	constexpr double amplitude = 0.5;
	constexpr int tones = 16;
	double ratio = in_rate / out_rate;
	auto frames = size_t(std::max(2048.0, std::ceil(16384 * ratio)));
	resampling_quality q;

	// The passband, in cycles per input sample, up to 0.8 of the lower Nyquist rate
	double pass_edge = 0.8 * std::min(0.5, 0.5 / ratio);
	for (int t = 0; t < tones; t++) {
		double f = 0.01 + (pass_edge - 0.01) * t / (tones - 1);
		sine_fit fit = fit_sine(resample(sine(frames, f, amplitude)), f * ratio);
		q.ripple = std::max(q.ripple, std::fabs(decibels(fit.amplitude / amplitude)));
		q.noise = std::max(q.noise, decibels(fit.residual / amplitude));
	}

	// Above the output's Nyquist rate, past the transition band
	double stop_from = 1.05 * 0.5 / ratio;
	if (stop_from < 0.49) {
		for (int t = 0; t < tones; t++) {
			double f = stop_from + (0.49 - stop_from) * t / (tones - 1);
			std::vector<float> out = resample(sine(frames, f, amplitude));
			double sum = 0;
			size_t from = out.size() / 4, to = out.size() - out.size() / 4;
			for (size_t i = from; i < to; i++)
				sum += double(out[i]) * out[i];
			double rms = std::sqrt(sum / double(std::max<size_t>(to - from, 1)));
			q.stopband = std::max(q.stopband, decibels(rms / (amplitude / std::numbers::sqrt2)));
		}
	}
	return q;
}

// The player's resampler, fed in slices as the player feeds it
inline resample_function player_resampler(resampler_kind kind, int zero_crossings, double ratio) {
	return [=](const std::vector<float>& input) {
		resampler r(kind, 1, zero_crossings);
		r.set_ratio(ratio);
		std::vector<float> out;
		for (size_t at = 0; at < input.size(); at += 960)
			r.process(input.data() + at, std::min<size_t>(960, input.size() - at), out);
		r.flush(out);
		return out;
	};
}

// swresample's default resampler between the integer rates
inline resample_function swresample(int in_rate, int out_rate) {
	return [=](const std::vector<float>& input) {
		AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
		SwrContext* swr = nullptr;
		std::vector<float> out;
		if (swr_alloc_set_opts2(&swr, &mono, AV_SAMPLE_FMT_FLT, out_rate, &mono, AV_SAMPLE_FMT_FLT, in_rate, 0, nullptr) < 0 || swr_init(swr) < 0) {
			swr_free(&swr);
			return out;
		}
		out.resize(size_t(swr_get_out_samples(swr, int(input.size()))) + 64);
		auto* to = reinterpret_cast<uint8_t*>(out.data());
		const auto* from = reinterpret_cast<const uint8_t*>(input.data());
		int n = swr_convert(swr, &to, int(out.size()), &from, int(input.size()));
		int total = std::max(n, 0);
		out.resize(size_t(total) + size_t(std::max(swr_get_out_samples(swr, 0), 0)) + 64);
		to = reinterpret_cast<uint8_t*>(out.data() + total);
		n = swr_convert(swr, &to, int(out.size()) - total, nullptr, 0);
		total += std::max(n, 0);
		out.resize(size_t(total));
		swr_free(&swr);
		return out;
	};
}

}
