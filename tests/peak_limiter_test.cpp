// The peak limiter keeps samples within full scale, turns loud frames down without changing their
// balance, and recovers its gain afterward

#include "audio/peak_limiter.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <cmath>
#include <random>
#include <vector>

using namespace tegu;

namespace {

constexpr int rate = 48000;

void quiet_samples_pass_unchanged() {
	peak_limiter limiter;
	std::vector<float> s = {0.5f, -0.25f, 1.0f, -1.0f};
	limiter.process(s.data(), 2, 2, rate, true);
	CHECK(s == std::vector<float>({0.5f, -0.25f, 1.0f, -1.0f}));
}

void loud_frame_peaks_at_full_scale_with_its_balance() {
	peak_limiter limiter;
	std::vector<float> s = {2.0f, -1.0f};
	limiter.process(s.data(), 1, 2, rate, true);
	CHECK(s[0] == 1.0f && s[1] == -0.5f);
}

void gain_recovers_after_the_release_time() {
	peak_limiter limiter;
	std::vector<float> s(size_t(rate), 0.5f);
	s[0] = 4.0f;
	limiter.process(s.data(), s.size(), 1, rate, true);
	CHECK(s[1] < 0.2f);
	size_t release = size_t(peak_limiter::release_seconds * rate);
	CHECK(s[release] > 0.3f && s[release] < 0.45f);
	CHECK(s.back() > 0.499f && s.back() <= 0.5f);
}

void without_limiting_samples_are_cut_off() {
	peak_limiter limiter;
	std::vector<float> s = {2.0f, -3.0f, 0.5f, -0.5f};
	limiter.process(s.data(), 2, 2, rate, false);
	CHECK(s == std::vector<float>({1.0f, -1.0f, 0.5f, -0.5f}));
}

void output_never_passes_full_scale() {
	std::mt19937 random(1);
	std::uniform_real_distribution<float> level(-20.0f, 20.0f);
	for (bool limit : {true, false}) {
		peak_limiter limiter;
		std::vector<float> s(20000);
		for (float& v : s)
			v = level(random);
		limiter.process(s.data(), s.size() / 2, 2, rate, limit);
		for (float v : s)
			CHECK(std::abs(v) <= 1.0f);
	}
}

}

int main() {
	const test::test_case tests[] = {
		{"quiet_samples_pass_unchanged", quiet_samples_pass_unchanged},
		{"loud_frame_peaks_at_full_scale_with_its_balance", loud_frame_peaks_at_full_scale_with_its_balance},
		{"gain_recovers_after_the_release_time", gain_recovers_after_the_release_time},
		{"without_limiting_samples_are_cut_off", without_limiting_samples_are_cut_off},
		{"output_never_passes_full_scale", output_never_passes_full_scale},
	};
	return test::run_tests(tests);
}
