// Streaming modules: playing to the end, the rate, the song's text, seeks, repeat and the settings

#include "openmpt/stream.hpp"

#include "support/check.hpp"
#include "support/mod_file.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace tegu;
using namespace tegu::openmpt;

namespace {

// A song of 8 rows, which last 0.96 seconds
std::optional<stream> open(const options& settings = {}) {
	std::string error;
	std::optional<stream> s = stream::open(test::mod_file().bytes(), 0, settings, error);
	CHECK(s.has_value());
	return s;
}

// Reads the frames in blocks, and the second each block starts at
std::vector<float> read(stream& s, size_t frames, std::vector<double>* starts = nullptr) {
	std::vector<float> out(frames * 2);
	size_t done = 0;
	while (done < frames) {
		double start = 0;
		size_t rendered = s.read(out.data() + done * 2, std::min<size_t>(1000, frames - done), start);
		if (rendered == 0)
			break;
		if (starts)
			starts->push_back(start);
		done += rendered;
	}
	out.resize(done * 2);
	return out;
}

std::string text(const std::vector<info_line>& lines, const char* name) {
	auto it = std::find_if(lines.begin(), lines.end(), [&](const info_line& line) { return line.first == name; });
	return it == lines.end() ? std::string() : it->second;
}

void plays_a_song_to_its_end() {
	std::optional<stream> s = open();
	if (!s)
		return;
	CHECK(s->sample_rate() == 48000);
	CHECK(std::abs(s->duration() - 0.96) < 0.01);
	size_t frames = read(*s, 3 * s->sample_rate()).size() / 2;
	CHECK(std::abs(double(frames) / s->sample_rate() - s->duration()) < 0.01);

	double start = 0;
	float sample[2];
	CHECK(s->read(sample, 1, start) == 0);
}

void the_song_sounds() {
	std::optional<stream> s = open();
	if (!s)
		return;
	std::vector<float> audio = read(*s, 4800);
	float loudest = 0;
	for (float sample : audio)
		loudest = std::max(loudest, std::abs(sample));
	CHECK(loudest > 0.05f);
}

void renders_at_the_rate_of_the_settings() {
	options settings;
	settings.rate = 1;
	std::optional<stream> s = open(settings);
	if (!s)
		return;
	CHECK(s->sample_rate() == 44100);
	CHECK(std::abs(double(read(*s, 3 * 44100).size() / 2) / 44100 - 0.96) < 0.01);
}

void describes_the_song() {
	std::optional<stream> s = open();
	if (!s)
		return;
	CHECK(text(s->tags(), "Title") == "test song");
	CHECK(text(s->file_info(), "Format") == "ProTracker MOD (M.K.)");
	CHECK(text(s->info(), "Module channels") == "4");
	CHECK(s->sub_songs().empty());
}

void a_file_that_isnt_a_module_is_reported() {
	std::string error;
	CHECK(!stream::open(std::vector<uint8_t>(100, 0x41), 0, {}, error));
	CHECK(error == "the file isn't a song libopenmpt can play, or it is cut short");
}

void seeks_to_a_second_and_back_from_the_end() {
	std::optional<stream> s = open();
	if (!s)
		return;
	// Rows start every 0.12 seconds, and the song goes to the one at or before the second
	s->seek(0.5);
	double start = 0;
	std::vector<float> block(2000);
	CHECK(s->read(block.data(), 1000, start) == 1000);
	CHECK(std::abs(start - 0.48) < 0.001);

	read(*s, 3 * s->sample_rate());
	s->seek(0);
	CHECK(s->read(block.data(), 1000, start) == 1000);
	CHECK(start == 0);
}

void repeat_plays_through_the_loop() {
	std::optional<stream> s = open();
	if (!s)
		return;
	s->set_repeat(true);
	std::vector<double> starts;
	size_t frames = read(*s, 3 * s->sample_rate(), &starts).size() / 2;
	CHECK(frames == 3 * s->sample_rate());

	// The times go back to the start of the song
	CHECK(std::is_sorted(starts.begin(), starts.end()) == false);
	CHECK(*std::max_element(starts.begin(), starts.end()) < s->duration() + 0.001);

	s->set_repeat(false);
	CHECK(read(*s, 3 * s->sample_rate()).size() / 2 < 3 * s->sample_rate());
}

// The first channel sits at the left under the song's own stereo, so no separation makes the sides
// equal
void stereo_separation_applies_while_playing() {
	std::optional<stream> s = open();
	if (!s)
		return;
	auto difference = [&] {
		s->seek(0.2);
		std::vector<float> audio = read(*s, 4800);
		float sum = 0;
		for (size_t i = 0; i < audio.size(); i += 2)
			sum += std::abs(audio[i] - audio[i + 1]);
		return sum;
	};
	CHECK(difference() > 1);
	options settings;
	settings.stereo_separation = 0;
	s->apply(settings);
	CHECK(difference() < 0.01f);
}

}

int main() {
	const test::test_case tests[] = {
		{"plays_a_song_to_its_end", plays_a_song_to_its_end},
		{"the_song_sounds", the_song_sounds},
		{"renders_at_the_rate_of_the_settings", renders_at_the_rate_of_the_settings},
		{"describes_the_song", describes_the_song},
		{"a_file_that_isnt_a_module_is_reported", a_file_that_isnt_a_module_is_reported},
		{"seeks_to_a_second_and_back_from_the_end", seeks_to_a_second_and_back_from_the_end},
		{"repeat_plays_through_the_loop", repeat_plays_through_the_loop},
		{"stereo_separation_applies_while_playing", stereo_separation_applies_while_playing},
	};
	return test::run_tests(tests);
}
