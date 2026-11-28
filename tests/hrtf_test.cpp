// Headphone virtualization: partitioned convolution impulse responses against the HRTF set for
// every speaker position, loading valid and invalid SOFA files, the diffuse-field equalization,
// which layouts are virtualized, and 7.1.4 convolution speed.
//
//   hrtf_test <the bundled SOFA file>

#include "audio/hrtf.hpp"
#include "audio/speaker_layout.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <random>
#include <vector>

using namespace tegu;

namespace {

std::filesystem::path sofa_path;

// Feeds an impulse on one channel through hrtf_virtualizer in irregular chunks and returns the
// flushed stereo output
std::vector<float> virtualize_impulse(const speaker_layout& layout, const hrtf_set& hrtf, size_t channel, size_t pre_zeros) {
	hrtf_virtualizer virt(layout, hrtf, 48000);
	size_t channels = layout.size();
	std::vector<float> in((pre_zeros + 1) * channels, 0.0f);
	in[pre_zeros * channels + channel] = 1.0f;

	std::vector<float> out;
	size_t pos = 0;
	constexpr size_t chunks[] = {17, 63, 256, 100};
	size_t ci = 0;
	while (pos < pre_zeros + 1) {
		size_t n = std::min(chunks[ci++ % std::size(chunks)], (pre_zeros + 1) - pos);
		virt.process(in.data() + pos * channels, n, out);
		pos += n;
	}
	virt.flush(out);
	return out;
}

void impulse_on_each_speaker_position_matches_hrir() {
	std::string error;
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	CHECK(hrtf != nullptr);
	if (!hrtf) {
		std::fprintf(stderr, "  default HRTF load failed: %s\n", error.c_str());
		return;
	}

	// Test 7.1.4 plus every remaining directional speaker position
	const speaker_layout layouts[] = {
		layout_of_name("5.1"),
		layout_of_name("7.1.4"),
		{
			TEGU_SPEAKER_FRONT_LEFT_OF_CENTER, TEGU_SPEAKER_FRONT_RIGHT_OF_CENTER,
			TEGU_SPEAKER_WIDE_LEFT, TEGU_SPEAKER_WIDE_RIGHT,
			TEGU_SPEAKER_BACK_CENTER, TEGU_SPEAKER_TOP_CENTER,
			TEGU_SPEAKER_TOP_FRONT_CENTER, TEGU_SPEAKER_TOP_BACK_CENTER,
			TEGU_SPEAKER_TOP_SIDE_LEFT, TEGU_SPEAKER_TOP_SIDE_RIGHT,
			TEGU_SPEAKER_BOTTOM_FRONT_CENTER, TEGU_SPEAKER_BOTTOM_FRONT_LEFT, TEGU_SPEAKER_BOTTOM_FRONT_RIGHT,
			TEGU_SPEAKER_UNKNOWN,
		},
	};

	for (const speaker_layout& layout : layouts) {
		for (size_t ch = 0; ch < layout.size(); ch++) {
			tegu_speaker sp = layout[ch];
			size_t pre = 37 + ch * 11; // non-block-aligned impulse offset
			std::vector<float> out = virtualize_impulse(layout, *hrtf, ch, pre);
			size_t frames = out.size() / 2;
			CHECK(frames > pre);

			// Samples before the impulse must be zero
			float pre_max = 0.0f;
			for (size_t i = 0; i < pre * 2; i++)
				pre_max = std::max(pre_max, std::fabs(out[i]));
			CHECK(pre_max < 1e-5f);

			if (std::optional<direction> dir = speaker_direction(sp)) {
				stereo_ir expected = hrtf->get_hrir(*dir, 48000);
				CHECK(!expected.left.empty());
				CHECK(frames >= pre + expected.left.size());
				float worst = 0.0f;
				float energy = 0.0f;
				for (size_t i = 0; i < expected.left.size(); i++) {
					worst = std::max(worst, std::fabs(out[(pre + i) * 2] - expected.left[i]));
					worst = std::max(worst, std::fabs(out[(pre + i) * 2 + 1] - expected.right[i]));
					energy += expected.left[i] * expected.left[i] + expected.right[i] * expected.right[i];
				}
				CHECK(energy > 1e-3f);
				CHECK(worst < 1e-4f);
				if (worst >= 1e-4f)
					std::fprintf(stderr, "  speaker %s off by %g\n", std::string(speaker_short_name(sp)).c_str(), double(worst));
			} else if (sp == TEGU_SPEAKER_LOW_FREQUENCY || sp == TEGU_SPEAKER_LOW_FREQUENCY_2) {
				CHECK(std::fabs(out[pre * 2] - 0.70710678f) < 1e-4f);
				CHECK(std::fabs(out[pre * 2 + 1] - 0.70710678f) < 1e-4f);
			} else if (sp == TEGU_SPEAKER_UNKNOWN) {
				float peak = 0.0f;
				for (float v : out)
					peak = std::max(peak, std::fabs(v));
				CHECK(peak < 1e-6f);
			}
		}
	}
}

void sofa_file_loads_and_non_sofa_fails_with_message() {
	std::string error;
	std::unique_ptr<hrtf_set> loaded = hrtf_set::load_file(sofa_path, error);
	CHECK(loaded != nullptr);
	CHECK(error.empty());
	if (loaded) {
		CHECK(loaded->sample_rate() == 48000); // the TH Köln set's own rate
		stereo_ir front = loaded->get_hrir({0.0f, 0.0f}, 48000);
		CHECK(!front.left.empty() && front.left.size() == front.right.size());
	}

	test::temporary_folder folder;
	std::filesystem::path bad_text = folder.path / "not_a_sofa.sofa";
	test::write_text(bad_text, "This is plain text, not an HDF5 / AES69 SOFA file.");
	std::string bad_error;
	CHECK(hrtf_set::load_file(bad_text, bad_error) == nullptr);
	CHECK(!bad_error.empty());

	std::string missing_error;
	CHECK(hrtf_set::load_file(folder.path / "missing.sofa", missing_error) == nullptr);
	CHECK(!missing_error.empty());
}

// The power of one ear's response at the frequency, by a direct DFT
double power_at(const std::vector<float>& ir, double hz, int rate) {
	double re = 0, im = 0;
	for (size_t i = 0; i < ir.size(); i++) {
		double phase = 2 * std::numbers::pi * hz * double(i) / rate;
		re += ir[i] * std::cos(phase);
		im -= ir[i] * std::sin(phase);
	}
	return re * re + im * im;
}

// The equalization makes the power of the measured responses, averaged over both ears and over the
// sphere, flat: each measurement counts by the share of the sphere nearer to it than to any other,
// worked out here by brute force over a dense even lattice. What's left is within 1 dB, which the
// smoothing to third octaves allows. Between measurements, interpolation loses some of the highs,
// which the equalization doesn't make up for.
void the_measured_responses_average_to_flat_over_the_sphere() {
	std::string error;
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	CHECK(hrtf != nullptr);
	if (!hrtf)
		return;
	std::vector<std::array<float, 3>> measured = hrtf->measured_directions();
	CHECK(measured.size() == 2702);

	// Each measurement's share of the sphere, from a Fibonacci lattice
	const size_t points = measured.size() * 64;
	std::vector<double> weight(measured.size(), 0.0);
	for (size_t i = 0; i < points; i++) {
		double z = 1 - 2 * (double(i) + 0.5) / double(points);
		double ring = std::sqrt(1 - z * z);
		double angle = std::numbers::pi * (3 - std::sqrt(5.0)) * double(i);
		double x = ring * std::cos(angle), y = ring * std::sin(angle);
		size_t nearest = 0;
		double nearest_dot = -2;
		for (size_t m = 0; m < measured.size(); m++) {
			double dot = x * measured[m][0] + y * measured[m][1] + z * measured[m][2];
			if (dot > nearest_dot) {
				nearest_dot = dot;
				nearest = m;
			}
		}
		weight[nearest] += 1.0 / double(points);
	}

	std::vector<stereo_ir> responses = hrtf->get_hrirs_cartesian(measured, hrtf->sample_rate());
	for (double hz : {100.0, 200.0, 500.0, 1000.0, 2000.0, 3000.0, 4000.0, 6000.0, 8000.0, 10000.0, 12000.0, 14000.0, 16000.0, 18000.0}) {
		double power = 0;
		for (size_t m = 0; m < responses.size(); m++)
			power += weight[m] * (power_at(responses[m].left, hz, hrtf->sample_rate()) + power_at(responses[m].right, hz, hrtf->sample_rate())) / 2;
		double db = 10 * std::log10(power);
		CHECK(std::fabs(db) < 1);
		if (std::fabs(db) >= 1)
			std::fprintf(stderr, "  %g Hz averages %.2f dB\n", hz, db);
	}
}

// A response at another rate than the set's keeps its gain
void a_response_at_another_rate_keeps_its_gain() {
	std::string error;
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	if (!hrtf)
		return;
	constexpr int other_rate = 44100;
	CHECK(hrtf->sample_rate() != other_rate);
	stereo_ir own = hrtf->get_hrir({30, 0}, hrtf->sample_rate());
	stereo_ir other = hrtf->get_hrir({30, 0}, other_rate);
	for (double hz : {200.0, 1000.0, 5000.0}) {
		double difference = 10 * std::log10(power_at(other.left, hz, other_rate) / power_at(own.left, hz, hrtf->sample_rate()));
		CHECK(std::fabs(difference) < 0.1);
	}
}

// Surround layouts are virtualized, and mono, stereo and their LFE aren't
void only_surround_layouts_are_virtualized() {
	for (const char* name : {"mono", "stereo", "2.1", "3.0", "3.1", "binaural", "downmix"})
		CHECK(!is_surround_layout(layout_of_name(name)));
	for (const char* name : {"3.0(back)", "quad", "5.1", "7.1", "7.1.4", "6.0(front)"})
		CHECK(is_surround_layout(layout_of_name(name)));
}

void convolution_of_7_1_4_stays_within_core_budget() {
	std::string error;
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	CHECK(hrtf != nullptr);
	if (!hrtf)
		return;
	speaker_layout layout = layout_of_name("7.1.4");
	CHECK(layout.size() == 12);

	hrtf_virtualizer virt(layout, *hrtf, 48000);
	constexpr int seconds = 5;
	constexpr size_t total_frames = 48000 * seconds;
	std::mt19937 rng(7);
	std::uniform_real_distribution<float> dist(-0.25f, 0.25f);
	std::vector<float> block(1024 * layout.size());
	for (float& s : block)
		s = dist(rng);

	std::vector<float> out;
	out.reserve(1024 * 2);
	auto start = std::chrono::steady_clock::now();
	for (size_t done = 0; done < total_frames; done += 1024) {
		size_t n = std::min<size_t>(1024, total_frames - done);
		out.clear();
		virt.process(block.data(), n, out);
	}
	double elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	double core_share_percent = elapsed_ms / (double(seconds) * 1000.0) * 100.0;
	std::printf("  7.1.4 convolution: %.1f ms for %d s (%.2f%% of one core)\n", elapsed_ms, seconds, core_share_percent);
	// Generous cap here so debug and AddressSanitizer runs pass while still catching regressions
	CHECK(core_share_percent < 15.0);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: hrtf_test <sofa file>\n");
		return 2;
	}
	sofa_path = argv[1];
	const test::test_case tests[] = {
		{"impulse_on_each_speaker_position_matches_hrir", impulse_on_each_speaker_position_matches_hrir},
		{"sofa_file_loads_and_non_sofa_fails_with_message", sofa_file_loads_and_non_sofa_fails_with_message},
		{"the_measured_responses_average_to_flat_over_the_sphere", the_measured_responses_average_to_flat_over_the_sphere},
		{"a_response_at_another_rate_keeps_its_gain", a_response_at_another_rate_keeps_its_gain},
		{"only_surround_layouts_are_virtualized", only_surround_layouts_are_virtualized},
		{"convolution_of_7_1_4_stays_within_core_budget", convolution_of_7_1_4_stays_within_core_budget},
	};
	return test::run_tests(tests);
}
