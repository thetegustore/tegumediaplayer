// Reading MIDI files: the order and times of their messages, format 2 files, loop points, text and
// files that aren't MIDI files

#include "midi/song.hpp"

#include "support/check.hpp"
#include "support/midi_file.hpp"
#include "support/run.hpp"

using namespace tegu;
using namespace tegu::midi;

namespace {

std::optional<song> read(const test::midi_file& file) {
	std::string error;
	std::optional<song> s = read_song(file.bytes(), error);
	CHECK(s.has_value());
	return s;
}

// Milliseconds from the start of the song
uint64_t ms(const song& s, uint64_t time) {
	return s.frame(time, 1000);
}

void merges_the_tracks_in_time_order() {
	test::midi_file file;
	file.tracks.resize(2);
	file.tracks[0].add(0, {0x90, 60, 100});
	file.tracks[0].add(480, {0x80, 60, 0});
	file.tracks[1].add(240, {0xC1, 5});
	file.tracks[1].add(240, {0x91, 64, 90}); // at the same tick as the first track's note off, after it
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(s->events.size() == 4);
	CHECK(s->events[0].message == 0x643C90);
	CHECK(s->events[1].message == 0x05C1);
	CHECK(s->events[2].message == 0x003C80);
	CHECK(s->events[3].message == 0x5A4091);
	CHECK(ms(*s, s->events[1].time) == 250);
	CHECK(ms(*s, s->events[3].time) == 500);
}

void running_status_carries_on() {
	test::midi_file file;
	file.tracks.resize(1);
	file.tracks[0].add(0, {0x90, 60, 100});
	file.tracks[0].add(10, {62, 100});
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(s->events.size() == 2 && s->events[1].message == 0x643E90);
}

// A quarter note lasts 0.5 s at first, then 1 s from the second quarter note on
void tempo_changes_set_the_times() {
	test::midi_file file;
	file.tracks.resize(2);
	file.tracks[0].add_tempo(480, 1000000);
	file.tracks[1].add(960, {0x90, 60, 100});
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(ms(*s, s->events[0].time) == 1500);
}

// 25 frames a second of 40 ticks each
void smpte_ticks_have_a_fixed_length() {
	test::midi_file file;
	file.division = uint16_t((uint8_t(-25) << 8) | 40);
	file.tracks.resize(1);
	file.tracks[0].add(500, {0x90, 60, 100});
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(ms(*s, s->events[0].time) == 500);
}

void format_2_tracks_play_one_after_the_other() {
	test::midi_file file;
	file.format = 2;
	file.tracks.resize(2);
	file.tracks[0].add(0, {0x90, 60, 100});
	file.tracks[0].end_delta = 960;
	file.tracks[1].add(480, {0x90, 62, 100});
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(s->events.size() == 2 && ms(*s, s->events[1].time) == 1500);
	CHECK(ms(*s, s->end) == 1500);
}

// The end is where the last track ends, after its last event
void the_end_is_the_end_of_the_last_track() {
	test::midi_file file;
	file.tracks.resize(2);
	file.tracks[0].add(0, {0x90, 60, 100});
	file.tracks[0].end_delta = 1920;
	file.tracks[1].add(480, {0x80, 60, 0});
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(ms(*s, s->end) == 2000);
	CHECK(s->loop_start == 0 && s->loop_end == s->end);
}

void system_exclusive_messages_get_their_f0() {
	test::midi_file file;
	file.tracks.resize(1);
	file.tracks[0].add(0, {0xF0, 5, 0x7E, 0x7F, 0x09, 0x01, 0xF7});
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(s->events.size() == 1 && s->events[0].sysex_size == 6);
	CHECK(s->sysex == std::vector<uint8_t>({0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7}));
}

void controller_111_starts_the_loop() {
	test::midi_file file;
	file.tracks.resize(1);
	file.tracks[0].add(480, {0xB0, 111, 0});
	file.tracks[0].add(480, {0x90, 60, 100});
	file.tracks[0].end_delta = 960;
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(ms(*s, s->loop_start) == 500);
	CHECK(s->loop_end == s->end);
}

void markers_set_the_loop() {
	test::midi_file file;
	file.tracks.resize(1);
	file.tracks[0].add_meta(480, 0x06, "loopStart");
	file.tracks[0].add_meta(960, 0x06, "LOOPEND");
	file.tracks[0].end_delta = 480;
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(ms(*s, s->loop_start) == 500);
	CHECK(ms(*s, s->loop_end) == 1500);
	CHECK(ms(*s, s->end) == 2000);
}

void a_loop_end_before_its_start_loops_the_whole_song() {
	test::midi_file file;
	file.tracks.resize(1);
	file.tracks[0].add_meta(480, 0x06, "loopEnd");
	file.tracks[0].add_meta(480, 0x06, "loopStart");
	file.tracks[0].end_delta = 480;
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(s->loop_start == 0 && s->loop_end == s->end);
}

void reads_the_title_and_copyright() {
	test::midi_file file;
	file.tracks.resize(2);
	file.tracks[0].add_meta(0, 0x03, "Song name");
	file.tracks[0].add_meta(0, 0x02, "(c) Someone");
	file.tracks[1].add_meta(0, 0x03, "Piano");
	std::optional<song> s = read(file);
	if (!s)
		return;
	CHECK(s->title == "Song name");
	CHECK(s->copyright == "(c) Someone");
}

void reads_a_riff_rmid_file() {
	test::midi_file file;
	file.riff = true;
	file.tracks.resize(1);
	file.tracks[0].add(0, {0x90, 60, 100});
	std::optional<song> s = read(file);
	CHECK(s && s->riff && s->events.size() == 1);
}

void rejects_what_isnt_a_midi_file() {
	std::string error;
	const uint8_t bytes[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 0, 0, 0, 0, 0, 0, 0, 0};
	CHECK(!read_song(bytes, error));
	CHECK(error == "the file isn't a MIDI file");

	test::midi_file file;
	file.division = 0;
	CHECK(!read_song(file.bytes(), error));
	CHECK(error == "the file's time division is 0");
}

}

int main() {
	const test::test_case tests[] = {
		{"merges_the_tracks_in_time_order", merges_the_tracks_in_time_order},
		{"running_status_carries_on", running_status_carries_on},
		{"tempo_changes_set_the_times", tempo_changes_set_the_times},
		{"smpte_ticks_have_a_fixed_length", smpte_ticks_have_a_fixed_length},
		{"format_2_tracks_play_one_after_the_other", format_2_tracks_play_one_after_the_other},
		{"the_end_is_the_end_of_the_last_track", the_end_is_the_end_of_the_last_track},
		{"system_exclusive_messages_get_their_f0", system_exclusive_messages_get_their_f0},
		{"controller_111_starts_the_loop", controller_111_starts_the_loop},
		{"markers_set_the_loop", markers_set_the_loop},
		{"a_loop_end_before_its_start_loops_the_whole_song", a_loop_end_before_its_start_loops_the_whole_song},
		{"reads_the_title_and_copyright", reads_the_title_and_copyright},
		{"reads_a_riff_rmid_file", reads_a_riff_rmid_file},
		{"rejects_what_isnt_a_midi_file", rejects_what_isnt_a_midi_file},
	};
	return test::run_tests(tests);
}
