// Playing Organya songs: when notes sound, the song's end and repeat, copies as snapshots, and the
// behaviors of other players that the options turn on

#include "organya/player.hpp"

#include "support/check.hpp"
#include "support/org_file.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace tegu;
using namespace tegu::organya;

namespace {

constexpr uint64_t frames_per_step = 4800; // at the org_file's 100 ms steps

player make_player(const test::org_file& file, const options& settings = {}) {
	std::optional<song> s = read_song(file.bytes());
	CHECK(s.has_value());
	return player(std::make_shared<const song>(s ? std::move(*s) : song()), builtin_soundbank(), settings);
}

// Renders the frames, or up to where the player stops
std::vector<float> render(player& p, size_t frames) {
	std::vector<float> out(frames * 2);
	size_t done = 0;
	while (done < frames) {
		size_t rendered = p.render(out.data() + done * 2, frames - done);
		if (rendered == 0)
			break;
		done += rendered;
	}
	out.resize(done * 2);
	return out;
}

// The first frame with sound in it
size_t first_sound(const std::vector<float>& out) {
	auto found = std::find_if(out.begin(), out.end(), [](float v) { return v != 0; });
	return size_t(found - out.begin()) / 2;
}

float peak(const std::vector<float>& out, size_t from, size_t to) {
	float result = 0;
	for (size_t i = from * 2; i < to * 2 && i < out.size(); i++)
		result = std::max(result, std::fabs(out[i]));
	return result;
}

// A song of 16 steps with one note on the first melody channel
test::org_file one_note(int32_t step, uint8_t pitch, uint8_t length) {
	test::org_file file;
	file.channels[0].notes = {{step, pitch, length, 200, 6}};
	return file;
}

// A song with one drum on the first drum channel, whose first sample isn't silence, so the first
// sound tells when the drum started. The resampler's first frame of a sound is its history of
// silence, and its second already blends in the first sample.
test::org_file one_drum(int32_t step) {
	test::org_file file;
	file.channels[8].notes = {{step, 30, 1, 200, 6}};
	return file;
}

void the_length_is_the_songs_end() {
	player p = make_player(one_note(0, 40, 4));
	CHECK(p.length() == 16 * frames_per_step);
}

// Step 2 starts at a pass, so the drum sounds from there
void a_note_sounds_from_its_step() {
	player p = make_player(one_drum(2));
	std::vector<float> out = render(p, 4 * frames_per_step);
	CHECK(first_sound(out) == 2 * frames_per_step + 1);
}

// Steps of 15 ms start in the middle of a pass. DirectSound takes the drum up at the next pass,
// and high precision at the step itself.
void a_note_starts_at_the_next_pass_or_with_high_precision_at_its_step() {
	test::org_file file = one_drum(1);
	file.step_ms = 15;
	player standard = make_player(file);
	CHECK(first_sound(render(standard, 4000)) == 960 + 1);
	player precise = make_player(file, {.high_precision = true});
	CHECK(first_sound(render(precise, 4000)) == 720 + 1);
}

void a_note_stops_after_its_length() {
	player p = make_player(one_note(0, 40, 2));
	std::vector<float> out = render(p, 6 * frames_per_step);
	CHECK(peak(out, 0, 2 * frames_per_step) > 0.1f);
	CHECK(peak(out, 4 * frames_per_step, 6 * frames_per_step) == 0);
}

void ends_at_the_songs_end_without_repeat() {
	player p = make_player(one_note(0, 40, 255));
	std::vector<float> out = render(p, 100 * frames_per_step);
	CHECK(out.size() / 2 == p.length());
	CHECK(p.ended());
	float rest[2];
	CHECK(p.render(rest, 1) == 0);
}

// A note that sounds through the end goes on sounding after the jump back to the repeat start
void repeat_goes_back_to_the_repeat_start_without_a_gap() {
	test::org_file file = one_note(0, 40, 255);
	file.repeat_start = 4;
	player p = make_player(file);
	p.set_repeat(true);

	std::vector<float> before(p.length() * 2 + 2000);
	before.resize(p.render(before.data(), before.size() / 2) * 2);
	CHECK(before.size() / 2 == p.length());
	CHECK(p.frame() == 4 * frames_per_step && p.repeated() && !p.ended());
	std::vector<float> after = render(p, frames_per_step);
	CHECK(after.size() / 2 == frames_per_step);

	// The wave crosses zero but never stays there
	std::vector<float> joined(before.end() - 200, before.end());
	joined.insert(joined.end(), after.begin(), after.begin() + 200);
	size_t zero_run = 0, longest = 0;
	for (size_t i = 0; i < joined.size(); i += 2) {
		zero_run = joined[i] == 0 ? zero_run + 1 : 0;
		longest = std::max(longest, zero_run);
	}
	CHECK(longest < 3);
}

void repeat_turned_on_at_the_end_goes_back() {
	player p = make_player(one_note(0, 40, 4));
	render(p, 100 * frames_per_step);
	CHECK(p.ended());
	p.set_repeat(true);
	CHECK(!p.ended() && p.frame() == 0);
}

void a_copy_plays_on_the_same() {
	test::org_file file = one_note(0, 40, 6);
	file.channels[8].notes = {{1, 40, 1, 200, 6}, {3, 50, 1, 150, 2}};
	player p = make_player(file);
	render(p, 7000);
	player copy = p;
	CHECK(render(copy, 50000) == render(p, 50000));
}

// Pizzicato notes play once, unless Cave Story's bug makes them sustain
void pizzicato_notes_play_once() {
	test::org_file file = one_note(0, 30, 255);
	file.channels[0].pizzicato = 1;
	player p = make_player(file);
	std::vector<float> out = render(p, 8 * frames_per_step);
	CHECK(peak(out, 0, frames_per_step) > 0.1f);
	CHECK(peak(out, 6 * frames_per_step, 8 * frames_per_step) == 0);

	player sustained = make_player(file, {.cs_pizzicato_bug = true});
	out = render(sustained, 8 * frames_per_step);
	CHECK(peak(out, 6 * frames_per_step, 8 * frames_per_step) > 0.1f);
}

void orgmaker_volume_levels_are_louder() {
	player normal = make_player(one_note(0, 40, 4));
	player loud = make_player(one_note(0, 40, 4), {.volume_levels = 1});
	CHECK(peak(render(loud, frames_per_step), 0, frames_per_step) > peak(render(normal, frames_per_step), 0, frames_per_step) * 1.2f);
}

// C is tuned to 262 Hz, or to 261.63 Hz with OrgMaker 2's tuning
void orgmaker_2_tuning_changes_the_frequency() {
	player normal = make_player(one_note(0, 36, 4));
	player tuned = make_player(one_note(0, 36, 4), {.tuning = tuning_orgmaker_2});
	CHECK(render(normal, frames_per_step) != render(tuned, frames_per_step));
}

// Two notes in the same octave: the second starts its wave over on the channel's other sound, or
// with OrgMaker 1.0's note change carries on the wave of the first
void orgmaker_1_note_changes_keep_the_sound() {
	test::org_file file;
	file.channels[0].notes = {{0, 40, 1, 200, 6}, {1, 42, 4, 200, 6}};
	player normal = make_player(file);
	player changed = make_player(file, {.note_changes = note_changes_orgmaker_1});
	std::vector<float> a = render(normal, 3 * frames_per_step);
	std::vector<float> b = render(changed, 3 * frames_per_step);
	CHECK(std::equal(a.begin(), a.begin() + frames_per_step * 2, b.begin()));
	CHECK(a != b);
}

// A volume change on the first channel while it plays no note turns down the note two channels on,
// which plays in the sixth octave
void volume_bug_1_0_changes_another_channels_note() {
	test::org_file file;
	file.channels[0].notes = {{2, 0xFF, 1, 0, 0xFF}};
	file.channels[2].notes = {{0, 64, 255, 200, 6}};
	player normal = make_player(file);
	player bugged = make_player(file, {.volume_bug_1_0 = true});
	float normal_peak = peak(render(normal, 4 * frames_per_step), 3 * frames_per_step, 4 * frames_per_step);
	float bugged_peak = peak(render(bugged, 4 * frames_per_step), 3 * frames_per_step, 4 * frames_per_step);
	CHECK(normal_peak > 0.1f && bugged_peak < normal_peak * 0.5f);
}

// The channel two on has events left, so Cave Story's bug applies its volume at every step, and the
// OrgMaker 1.0 bug still turns its note down
void the_volume_bugs_work_together() {
	test::org_file file;
	file.channels[0].notes = {{2, 0xFF, 1, 0, 0xFF}, {12, 0xFF, 1, 0, 0xFF}};
	file.channels[2].notes = {{0, 64, 255, 200, 6}, {14, 0xFF, 1, 200, 0xFF}};
	player normal = make_player(file, {.cs_volume_bug = true});
	player bugged = make_player(file, {.volume_bug_1_0 = true, .cs_volume_bug = true});
	float normal_peak = peak(render(normal, 4 * frames_per_step), 3 * frames_per_step, 4 * frames_per_step);
	float bugged_peak = peak(render(bugged, 4 * frames_per_step), 3 * frames_per_step, 4 * frames_per_step);
	CHECK(normal_peak > 0.1f && bugged_peak < normal_peak * 0.5f);
}

// The last event of a channel turns its volume down, which Cave Story's bug ignores
void cs_volume_bug_ignores_the_last_volume_change() {
	test::org_file file;
	file.channels[0].notes = {{0, 40, 255, 200, 6}, {2, 0xFF, 1, 0, 0xFF}};
	player normal = make_player(file);
	player bugged = make_player(file, {.cs_volume_bug = true});
	std::vector<float> a = render(normal, 4 * frames_per_step);
	std::vector<float> b = render(bugged, 4 * frames_per_step);
	CHECK(peak(a, 0, frames_per_step) > 0.1f && peak(b, 0, frames_per_step) > 0.1f);
	CHECK(peak(a, 3 * frames_per_step, 4 * frames_per_step) < peak(b, 3 * frames_per_step, 4 * frames_per_step) * 0.5f);
}

// The first drum channel plays Cave Story's first drum whatever the song asks for, and the seventh
// stays silent
void cs_percussion_plays_cave_storys_drums() {
	const options cave_story = {.cs_percussion = true};
	test::org_file asked;
	asked.channels[8] = {1000, 1, 0, {{0, 30, 1, 200, 6}}};
	test::org_file first_drum;
	first_drum.channels[8] = {1000, 0, 0, {{0, 30, 1, 200, 6}}};
	player played = make_player(asked, cave_story);
	player expected = make_player(first_drum);
	CHECK(render(played, frames_per_step) == render(expected, frames_per_step));

	test::org_file seventh;
	seventh.channels[14] = {1000, 0, 0, {{0, 30, 1, 200, 6}}};
	player silent = make_player(seventh, cave_story);
	CHECK(peak(render(silent, frames_per_step), 0, frames_per_step) == 0);
}

void no_volume_ramp_changes_volumes_at_once() {
	test::org_file file;
	file.channels[0].notes = {{0, 40, 255, 200, 6}, {1, 0xFF, 1, 50, 0xFF}};
	player ramped = make_player(file);
	player jumped = make_player(file, {.no_volume_ramp = true});
	std::vector<float> a = render(ramped, 2 * frames_per_step);
	std::vector<float> b = render(jumped, 2 * frames_per_step);
	CHECK(std::equal(a.begin(), a.begin() + frames_per_step * 2, b.begin()));
	CHECK(a != b);
}

// A note of one 1 ms step at step 1 starts and ends between the first two passes, so DirectSound's
// loop bug keeps it looping to the end of the song
void a_note_that_ends_before_its_first_pass_loops_on() {
	test::org_file file = one_note(1, 40, 1);
	file.step_ms = 1;
	file.repeat_end = 100;
	player bugged = make_player(file);
	player fixed = make_player(file, {.no_loop_bug = true});
	CHECK(peak(render(bugged, 4800), 4000, 4800) > 0.1f);
	CHECK(peak(render(fixed, 4800), 4000, 4800) == 0);
}

}

int main() {
	const test::test_case tests[] = {
		{"the_length_is_the_songs_end", the_length_is_the_songs_end},
		{"a_note_sounds_from_its_step", a_note_sounds_from_its_step},
		{"a_note_starts_at_the_next_pass_or_with_high_precision_at_its_step", a_note_starts_at_the_next_pass_or_with_high_precision_at_its_step},
		{"a_note_stops_after_its_length", a_note_stops_after_its_length},
		{"ends_at_the_songs_end_without_repeat", ends_at_the_songs_end_without_repeat},
		{"repeat_goes_back_to_the_repeat_start_without_a_gap", repeat_goes_back_to_the_repeat_start_without_a_gap},
		{"repeat_turned_on_at_the_end_goes_back", repeat_turned_on_at_the_end_goes_back},
		{"a_copy_plays_on_the_same", a_copy_plays_on_the_same},
		{"pizzicato_notes_play_once", pizzicato_notes_play_once},
		{"orgmaker_volume_levels_are_louder", orgmaker_volume_levels_are_louder},
		{"orgmaker_2_tuning_changes_the_frequency", orgmaker_2_tuning_changes_the_frequency},
		{"orgmaker_1_note_changes_keep_the_sound", orgmaker_1_note_changes_keep_the_sound},
		{"volume_bug_1_0_changes_another_channels_note", volume_bug_1_0_changes_another_channels_note},
		{"the_volume_bugs_work_together", the_volume_bugs_work_together},
		{"cs_volume_bug_ignores_the_last_volume_change", cs_volume_bug_ignores_the_last_volume_change},
		{"cs_percussion_plays_cave_storys_drums", cs_percussion_plays_cave_storys_drums},
		{"no_volume_ramp_changes_volumes_at_once", no_volume_ramp_changes_volumes_at_once},
		{"a_note_that_ends_before_its_first_pass_loops_on", a_note_that_ends_before_its_first_pass_loops_on},
	};
	return test::run_tests(tests);
}
