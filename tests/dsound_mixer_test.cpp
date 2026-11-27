// The DirectSound mixer: where a sound's samples land in the output, when calls take effect, how
// gains slide, and copies as snapshots

#include "dsound/dsound_mixer.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using namespace tegu;
using namespace tegu::dsound;

namespace {

// Unsigned 8-bit samples that count up from silence, so each output frame tells which sample it is
std::vector<uint8_t> ramp(size_t frames) {
	std::vector<uint8_t> samples(frames);
	for (size_t i = 0; i < frames; i++)
		samples[i] = uint8_t(128 + i % 100);
	return samples;
}

float sample_value(uint8_t raw) {
	return (float(raw) - 128) / 128;
}

std::vector<float> render(mixer& m, size_t frames) {
	std::vector<float> out(frames * 2);
	m.render(out.data(), frames);
	return out;
}

bool silent(const std::vector<float>& out) {
	return std::all_of(out.begin(), out.end(), [](float v) { return v == 0; });
}

void is_silent_without_sounds() {
	mixer m;
	CHECK(silent(render(m, 1000)));
}

constexpr interpolation_mode every_interpolation[] = {interpolation_mode::lagrange, interpolation_mode::sinc, interpolation_mode::linear, interpolation_mode::nearest};

// The resampler's output trails the newest frame it read by 2, whatever its interpolation
void plays_a_sound_at_the_output_rate_two_frames_late() {
	for (interpolation_mode mode : every_interpolation) {
		mixer m({.interpolation = mode});
		std::vector<uint8_t> samples = ramp(300);
		size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
		m.play(sound, true);
		std::vector<float> out = render(m, 600);
		CHECK(out[0] == 0 && out[3] == 0);
		for (size_t k = 2; k < 600; k++) {
			float expected = sample_value(samples[(k - 2) % samples.size()]);
			CHECK(std::fabs(out[k * 2] - expected) < 1e-6f && out[k * 2 + 1] == out[k * 2]);
		}
	}
}

// A sound at half the output rate plays each frame, and between two frames each interpolation
// gives its own value
void each_interpolation_fills_in_between_frames() {
	std::vector<uint8_t> samples = ramp(100);
	auto halfway = [&](interpolation_mode mode, size_t frame) {
		mixer m({.interpolation = mode});
		size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate / 2);
		m.play(sound, true);
		std::vector<float> out = render(m, 400);
		return std::pair{out[(4 + frame * 2) * 2], out[(5 + frame * 2) * 2]};
	};
	for (size_t frame = 10; frame < 20; frame++) {
		float a = sample_value(samples[frame]);
		float b = sample_value(samples[frame + 1]);
		auto [on_linear, between_linear] = halfway(interpolation_mode::linear, frame);
		CHECK(std::fabs(on_linear - a) < 1e-6f && std::fabs(between_linear - (a + b) / 2) < 1e-6f);
		auto [on_nearest, between_nearest] = halfway(interpolation_mode::nearest, frame);
		CHECK(on_nearest == a && between_nearest == b);

		// On a ramp, the sinc lands between its frames
		auto [on_sinc, between_sinc] = halfway(interpolation_mode::sinc, frame);
		CHECK(std::fabs(on_sinc - a) < 1e-6f && between_sinc > a && between_sinc < b);
	}
}

// The interpolations read a sound at the same moments, so switching one doesn't shift a wave against
// the others and break the phasing of a song. On a slow sine at an uneven rate, a shift of a quarter
// frame would differ by about 0.004.
void every_interpolation_reads_at_the_same_moments() {
	std::vector<uint8_t> sine(400 * 2);
	for (size_t i = 0; i < 400; i++) {
		auto value = int16_t(std::lround(16384 * std::sin(2 * 3.14159265358979 * double(i) / 200)));
		std::memcpy(&sine[i * 2], &value, sizeof(value));
	}
	auto play = [&](interpolation_mode mode) {
		mixer m({.interpolation = mode});
		size_t sound = m.add_sound(sine, sample_format::s16, 1, 31013);
		m.play(sound, true);
		return render(m, 3000);
	};
	std::vector<float> lagrange = play(interpolation_mode::lagrange);
	for (interpolation_mode mode : {interpolation_mode::sinc, interpolation_mode::linear}) {
		std::vector<float> other = play(mode);
		float most = 0;
		for (size_t k = 100; k < 3000; k++)
			most = std::max(most, std::fabs(other[k * 2] - lagrange[k * 2]));
		CHECK(most < 0.0005f);
	}
}

// The sinc's weights sum to 1, so a constant sound stays at its level between frames
void a_constant_sound_stays_constant_with_sinc() {
	mixer m({.interpolation = interpolation_mode::sinc});
	std::vector<uint8_t> samples(100, 192);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, 31000);
	m.play(sound, true);
	std::vector<float> out = render(m, 2000);
	for (size_t k = 20; k < 2000; k++)
		CHECK(std::fabs(out[k * 2] - sample_value(192)) < 1e-5f);
}

void calls_take_effect_at_the_next_pass() {
	mixer m;
	std::vector<uint8_t> samples(100, 255);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
	render(m, 100);
	m.play(sound, true);
	CHECK(silent(render(m, pass_frames - 100)));
	std::vector<float> out = render(m, pass_frames);
	CHECK(out[2 * 2] > 0.9f);
}

void calls_take_effect_at_the_next_frame_with_high_precision() {
	mixer m({.high_precision = true});
	std::vector<uint8_t> samples(100, 255);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
	render(m, 100);
	m.play(sound, true);
	std::vector<float> out = render(m, 10);
	CHECK(out[2 * 2] > 0.9f);
}

// A slow sound reads less than a frame in a short pass, and plays on the same as in whole passes
void a_slow_sound_plays_the_same_in_short_passes() {
	std::vector<uint8_t> samples = ramp(300);
	auto play = [&](size_t chunk) {
		mixer m({.high_precision = true, .interpolation = interpolation_mode::linear});
		size_t sound = m.add_sound(samples, sample_format::u8, 1, 22050);
		m.set_frequency(sound, 100);
		m.play(sound, true);
		std::vector<float> out(pass_frames * 20 * 2);
		for (size_t done = 0; done < pass_frames * 20; done += chunk)
			m.render(out.data() + done * 2, chunk);
		return out;
	};
	CHECK(play(pass_frames / 8) == play(pass_frames));
}

void a_one_shot_stops_at_its_end() {
	mixer m;
	std::vector<uint8_t> samples(100, 255);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
	m.play(sound, false);
	std::vector<float> out = render(m, pass_frames * 2);
	CHECK(out[50 * 2] > 0.9f);
	CHECK(std::all_of(out.begin() + 110 * 2, out.end(), [](float v) { return v == 0; }));
}

// A Play call before the sound's first pass keeps it looping, unless the loop bug is off. After the
// first pass the call ends the loop either way.
void the_loop_bug_ignores_play_before_the_first_pass() {
	std::vector<uint8_t> samples(100, 255);
	auto still_playing = [&](bool loop_bug, bool after_a_pass) {
		mixer m({.loop_bug = loop_bug});
		size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
		m.play(sound, true);
		if (after_a_pass)
			render(m, pass_frames);
		m.play(sound, false);
		render(m, pass_frames);
		return !silent(render(m, pass_frames));
	};
	CHECK(still_playing(true, false));
	CHECK(!still_playing(false, false));
	CHECK(!still_playing(true, true));
}

// The volume takes 192 frames to slide down, from the first frame of the pass after the change
void a_volume_change_slides_over_4_ms() {
	mixer m;
	std::vector<uint8_t> samples(100, 255);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
	m.play(sound, true);
	render(m, pass_frames);
	m.set_volume(sound, -10000);
	std::vector<float> out = render(m, pass_frames);
	for (size_t k = 1; k < 192; k++)
		CHECK(out[k * 2] < out[(k - 1) * 2]);
	CHECK(out[96 * 2] > 0.4f && out[96 * 2] < 0.6f);
	CHECK(out[192 * 2] < 0.0001f && out[192 * 2] == out[400 * 2]);
}

void without_slides_a_volume_change_jumps() {
	mixer m({.gain_slides = false});
	std::vector<uint8_t> samples(100, 255);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
	m.play(sound, true);
	render(m, pass_frames);
	m.set_volume(sound, -10000);
	std::vector<float> out = render(m, pass_frames);
	CHECK(out[0] < 0.0001f);
}

void pan_turns_down_the_other_side() {
	mixer m;
	std::vector<uint8_t> samples(100, 255);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, output_rate);
	m.set_pan(sound, 10000);
	m.play(sound, true);
	std::vector<float> out = render(m, pass_frames);
	CHECK(out[100 * 2] < 0.0001f && out[100 * 2 + 1] > 0.9f);
}

void a_frequency_out_of_range_changes_nothing() {
	std::vector<uint8_t> samples = ramp(300);
	auto played = [&](uint32_t frequency) {
		mixer m;
		size_t sound = m.add_sound(samples, sample_format::u8, 1, 22050);
		m.set_frequency(sound, frequency);
		m.play(sound, true);
		return render(m, pass_frames);
	};
	CHECK(played(99) == played(0));
	CHECK(played(200001) == played(0));
	CHECK(played(44100) != played(0));
}

void a_copy_plays_on_the_same() {
	mixer m;
	std::vector<uint8_t> samples = ramp(300);
	size_t sound = m.add_sound(samples, sample_format::u8, 1, 30000);
	m.play(sound, true);
	render(m, 700);
	m.set_volume(sound, -500);
	mixer copy = m;
	CHECK(render(copy, 2000) == render(m, 2000));
}

}

int main() {
	const test::test_case tests[] = {
		{"is_silent_without_sounds", is_silent_without_sounds},
		{"plays_a_sound_at_the_output_rate_two_frames_late", plays_a_sound_at_the_output_rate_two_frames_late},
		{"each_interpolation_fills_in_between_frames", each_interpolation_fills_in_between_frames},
		{"every_interpolation_reads_at_the_same_moments", every_interpolation_reads_at_the_same_moments},
		{"a_constant_sound_stays_constant_with_sinc", a_constant_sound_stays_constant_with_sinc},
		{"calls_take_effect_at_the_next_pass", calls_take_effect_at_the_next_pass},
		{"calls_take_effect_at_the_next_frame_with_high_precision", calls_take_effect_at_the_next_frame_with_high_precision},
		{"a_slow_sound_plays_the_same_in_short_passes", a_slow_sound_plays_the_same_in_short_passes},
		{"a_one_shot_stops_at_its_end", a_one_shot_stops_at_its_end},
		{"the_loop_bug_ignores_play_before_the_first_pass", the_loop_bug_ignores_play_before_the_first_pass},
		{"a_volume_change_slides_over_4_ms", a_volume_change_slides_over_4_ms},
		{"without_slides_a_volume_change_jumps", without_slides_a_volume_change_jumps},
		{"pan_turns_down_the_other_side", pan_turns_down_the_other_side},
		{"a_frequency_out_of_range_changes_nothing", a_frequency_out_of_range_changes_nothing},
		{"a_copy_plays_on_the_same", a_copy_plays_on_the_same},
	};
	return test::run_tests(tests);
}
