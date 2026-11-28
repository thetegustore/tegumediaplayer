// The time to load the bundled HRTF set and make filters from it, and the CPU cost of partitioned
// HRTF convolution for 7.1.4 (12 channels), 5.1 (6 channels), and 3rd-order Ambisonics (16 channels)
// at 48 kHz, as a percentage of one CPU core.

#include "audio/ambisonics.hpp"
#include "audio/hrtf.hpp"
#include "audio/speaker_layout.hpp"

#include <pffft/pffft.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace tegu;

namespace {

constexpr int sample_rate = 48000;
constexpr int audio_seconds = 60;
constexpr size_t chunk_frames = 1024;

template <class Processor>
void measure(const char* name, Processor& proc, size_t channels) {
	std::mt19937 rng(1);
	std::uniform_real_distribution<float> dist(-0.25f, 0.25f);
	std::vector<float> chunk(chunk_frames * channels);
	for (float& s : chunk)
		s = dist(rng);

	std::vector<float> out;
	out.reserve(chunk_frames * 2);

	// Warm up caches
	for (int i = 0; i < 16; i++) {
		out.clear();
		proc.process(chunk.data(), chunk_frames, out);
	}
	proc.reset();

	double best_ms = 1e9;
	constexpr size_t total_frames = size_t(sample_rate) * audio_seconds;
	for (int run = 0; run < 3; run++) {
		proc.reset();
		auto start = std::chrono::steady_clock::now();
		for (size_t done = 0; done < total_frames; done += chunk_frames) {
			size_t n = std::min(chunk_frames, total_frames - done);
			out.clear();
			proc.process(chunk.data(), n, out);
		}
		double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		best_ms = std::min(best_ms, ms);
	}
	double share = best_ms / (double(audio_seconds) * 1000.0) * 100.0;
	std::printf("  %-26s %6.1f ms for %d s  (%5.2f%% of one core)\n", name, best_ms, audio_seconds, share);
}

}

int main() {
	std::string error;
	auto load_start = std::chrono::steady_clock::now();
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	double load_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - load_start).count();
	if (!hrtf) {
		std::fprintf(stderr, "Failed to load default HRTF: %s\n", error.c_str());
		return 1;
	}
	auto build_start = std::chrono::steady_clock::now();
	speaker_layout layout_51 = layout_of_name("5.1");
	hrtf_virtualizer v51(layout_51, *hrtf, sample_rate);
	double build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - build_start).count();
	std::printf("Loading and equalizing the bundled set took %.1f ms, and the 5.1 filters %.1f ms\n", load_ms, build_ms);
	std::printf("HRTF partitioned convolution benchmark (%d Hz, block %zu, pffft SIMD %s x%d, filter %zu samples)\n",
		sample_rate, partitioned_convolver::block_size, pffft_simd_arch(), pffft_simd_size(), v51.filter_length());
	measure("5.1 (6 ch)", v51, layout_51.size());

	speaker_layout layout_714 = layout_of_name("7.1.4");
	hrtf_virtualizer v714(layout_714, *hrtf, sample_rate);
	measure("7.1.4 (12 ch)", v714, layout_714.size());

	ambisonic_format hoa3{3, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false};
	ambisonic_renderer a3(hoa3, *hrtf, sample_rate);
	measure("Ambisonics 3rd order (16ch)", a3, size_t(hoa3.total_channels()));
	return 0;
}
