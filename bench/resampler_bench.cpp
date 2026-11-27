// The quality and the CPU time of each of the player's resamplers and sinc filter lengths beside
// swresample's default resampler, at common rate pairs and playing speeds
//
//   tegu_resampler_bench           quality and time
//   tegu_resampler_bench --time    time only

#include "audio/resampler.hpp"
#include "support/resampling_quality.hpp"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>

using namespace tegu;

namespace {

struct rate_pair {
	int in;
	int out;
	double speed;
};

constexpr rate_pair pairs[] = {
	{44100, 48000, 1},
	{48000, 44100, 1},
	{96000, 48000, 1},
	{48000, 96000, 1},
	{22050, 48000, 1},
	{192000, 48000, 1},
	{48000, 48000, 1.25},
	{44100, 48000, 2},
	{44100, 48000, 3},
	{48000, 48000, 0.5},
	{44100, 48000, 0.01},
};

constexpr int lengths[] = {8, 12, 16, 20, 24, 32, 48, 64};

void print_quality(const char* name, const test::resampling_quality& q) {
	std::printf("  %-14s ripple %8.4f dB  stopband %8.1f dB  noise %8.1f dB\n", name, q.ripple, q.stopband, q.noise);
}

void quality() {
	for (const rate_pair& p : pairs) {
		double in_rate = p.in * p.speed;
		double ratio = in_rate / p.out;
		std::printf("%d Hz to %d Hz at speed %g\n", p.in, p.out, p.speed);
		print_quality("swresample", test::measure_resampling(test::swresample(int(std::lround(in_rate)), p.out), in_rate, p.out));
		for (int zero_crossings : lengths) {
			std::string name = "sinc " + std::to_string(zero_crossings);
			print_quality(name.c_str(), test::measure_resampling(test::player_resampler(resampler_kind::sinc, zero_crossings, ratio), in_rate, p.out));
		}
		print_quality("cubic", test::measure_resampling(test::player_resampler(resampler_kind::cubic, 0, ratio), in_rate, p.out));
		print_quality("linear", test::measure_resampling(test::player_resampler(resampler_kind::linear, 0, ratio), in_rate, p.out));
		print_quality("nearest", test::measure_resampling(test::player_resampler(resampler_kind::nearest, 0, ratio), in_rate, p.out));
	}
}

// Milliseconds to resample seconds of stereo noise, the best of a few runs
double time_player(resampler_kind kind, int zero_crossings, const rate_pair& p, const std::vector<float>& noise) {
	double best = 1e9;
	for (int run = 0; run < 3; run++) {
		resampler r(kind, 2, zero_crossings);
		r.set_ratio(p.in * p.speed / p.out);
		std::vector<float> out;
		out.reserve(noise.size() * 4);
		auto start = std::chrono::steady_clock::now();
		for (size_t at = 0; at < noise.size(); at += 960 * 2) {
			out.clear();
			r.process(noise.data() + at, std::min<size_t>(960, (noise.size() - at) / 2), out);
		}
		best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
	return best;
}

double time_swresample(const rate_pair& p, const std::vector<float>& noise) {
	double best = 1e9;
	for (int run = 0; run < 3; run++) {
		AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
		SwrContext* swr = nullptr;
		swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_FLT, p.out, &stereo, AV_SAMPLE_FMT_FLT, int(std::lround(p.in * p.speed)), 0, nullptr);
		swr_init(swr);
		std::vector<float> out(960 * 2 * 8);
		auto start = std::chrono::steady_clock::now();
		for (size_t at = 0; at < noise.size(); at += 960 * 2) {
			auto* to = reinterpret_cast<uint8_t*>(out.data());
			const auto* from = reinterpret_cast<const uint8_t*>(noise.data() + at);
			swr_convert(swr, &to, int(out.size() / 2), &from, int(std::min<size_t>(960, (noise.size() - at) / 2)));
		}
		best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
		swr_free(&swr);
	}
	return best;
}

void timing() {
	constexpr int seconds = 30;
	const rate_pair timed[] = {{44100, 48000, 1}, {48000, 44100, 1}, {48000, 48000, 1.25}, {44100, 48000, 3}};
	for (const rate_pair& p : timed) {
		std::mt19937 random(1);
		std::uniform_real_distribution<float> sample(-0.5f, 0.5f);
		std::vector<float> noise(size_t(p.in) * seconds * 2);
		for (float& s : noise)
			s = sample(random);
		std::printf("%d s of stereo, %d Hz to %d Hz at speed %g, in ms\n", seconds, p.in, p.out, p.speed);
		std::printf("  %-14s %8.1f\n", "swresample", time_swresample(p, noise));
		for (int zero_crossings : lengths) {
			std::string name = "sinc " + std::to_string(zero_crossings);
			std::printf("  %-14s %8.1f\n", name.c_str(), time_player(resampler_kind::sinc, zero_crossings, p, noise));
		}
		std::printf("  %-14s %8.1f\n", "cubic", time_player(resampler_kind::cubic, 0, p, noise));
		std::printf("  %-14s %8.1f\n", "linear", time_player(resampler_kind::linear, 0, p, noise));
		std::printf("  %-14s %8.1f\n", "nearest", time_player(resampler_kind::nearest, 0, p, noise));
	}
}

}

int main(int argc, char** argv) {
	bool time_only = argc == 2 && std::strcmp(argv[1], "--time") == 0;
	if (!time_only)
		quality();
	timing();
	return 0;
}
