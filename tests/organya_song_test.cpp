// Reading Organya songs: what a file holds, the files that aren't songs, and the values no editor
// writes

#include "organya/song.hpp"

#include "support/check.hpp"
#include "support/org_file.hpp"
#include "support/run.hpp"

using namespace tegu;
using namespace tegu::organya;

namespace {

void reads_a_song() {
	test::org_file file;
	file.step_ms = 120;
	file.repeat_start = 4;
	file.repeat_end = 64;
	file.channels[1] = {1100, 33, 1, {{0, 40, 8, 200, 3}, {16, 41, 4, 0xFF, 0xFF}}};
	file.channels[9] = {1000, 7, 0, {{2, 30, 1, 180, 6}}};
	std::optional<song> s = read_song(file.bytes());
	CHECK(s.has_value());
	if (!s)
		return;
	CHECK(s->version == 2 && s->step_ms == 120 && s->repeat_start == 4 && s->repeat_end == 64);
	const channel& melody = s->channels[1];
	CHECK(melody.finetune == 1100 && melody.instrument == 33 && melody.pizzicato);
	CHECK(melody.events.size() == 2);
	CHECK(melody.events[0].position == 0 && melody.events[0].pitch == 40 && melody.events[0].length == 8 && melody.events[0].volume == 200 && melody.events[0].pan == 3);
	CHECK(melody.events[1].position == 16 && melody.events[1].volume == unchanged && melody.events[1].pan == unchanged);
	CHECK(s->channels[9].instrument == 7 && s->channels[9].events.size() == 1 && s->channels[9].events[0].pitch == 30);
	CHECK(s->channels[0].events.empty());
}

void reads_the_text_of_orgmaker_3() {
	test::org_file file;
	file.version = 3;
	file.title = "Song";
	file.author = "Someone";
	file.song_version = "1.1";
	file.comment = "A comment";
	std::optional<song> s = read_song(file.bytes());
	CHECK(s && s->title == "Song" && s->author == "Someone" && s->song_version == "1.1" && s->comment == "A comment");
}

void refuses_files_that_arent_songs() {
	std::string text = "RIFF....WAVEfmt ";
	CHECK(!read_song(std::vector<uint8_t>(text.begin(), text.end())));

	test::org_file file;
	file.version = 4;
	CHECK(!read_song(file.bytes()));
}

void refuses_a_song_that_is_cut_short() {
	test::org_file file;
	file.channels[0].notes = {{0, 40, 8, 200, 6}, {8, 42, 8, 200, 6}};
	std::vector<uint8_t> bytes = file.bytes();
	bytes.pop_back();
	CHECK(!read_song(bytes));
}

void version_1_has_no_pizzicato() {
	test::org_file file;
	file.version = 1;
	file.channels[0].pizzicato = 1;
	std::optional<song> s = read_song(file.bytes());
	CHECK(s && !s->channels[0].pizzicato);
}

void fixes_values_out_of_range() {
	test::org_file file;
	file.channels[0] = {1000, 150, 0, {{0, 200, 0, 100, 20}}};
	file.channels[8].instrument = 42;
	std::optional<song> s = read_song(file.bytes());
	CHECK(s.has_value());
	if (!s)
		return;
	const event& e = s->channels[0].events[0];
	CHECK(e.pitch == unchanged && e.length == 1 && e.pan == default_pan);
	CHECK(s->channels[0].instrument == 0 && s->channels[8].instrument == 0);
}

void a_step_of_0_ms_becomes_1_ms() {
	test::org_file file;
	file.step_ms = 0;
	std::optional<song> s = read_song(file.bytes());
	CHECK(s && s->step_ms == 1);
}

}

int main() {
	const test::test_case tests[] = {
		{"reads_a_song", reads_a_song},
		{"reads_the_text_of_orgmaker_3", reads_the_text_of_orgmaker_3},
		{"refuses_files_that_arent_songs", refuses_files_that_arent_songs},
		{"refuses_a_song_that_is_cut_short", refuses_a_song_that_is_cut_short},
		{"version_1_has_no_pizzicato", version_1_has_no_pizzicato},
		{"fixes_values_out_of_range", fixes_values_out_of_range},
		{"a_step_of_0_ms_becomes_1_ms", a_step_of_0_ms_becomes_1_ms},
	};
	return test::run_tests(tests);
}
