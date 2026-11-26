// Streaming VGM files: playing to the end, compressed files, the song's text, seeks, repeat and the
// rate

#include "vgm/stream.hpp"

#include "support/check.hpp"
#include "support/gzip_bytes.hpp"
#include "support/run.hpp"
#include "support/vgm_file.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace tegu;
using namespace tegu::vgm;

namespace {

// A song of half a second and a loop of half a second
std::optional<stream> open(const std::vector<uint8_t>& bytes, const options& settings = {}) {
	std::string error;
	std::optional<stream> s = stream::open(bytes, settings, error);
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
	std::optional<stream> s = open(test::vgm_file().bytes());
	if (!s)
		return;
	CHECK(s->sample_rate() == 48000);

	// The loop is played once
	CHECK(std::abs(s->duration() - 1) < 0.01);
	size_t frames = read(*s, 4 * s->sample_rate()).size() / 2;
	CHECK(std::abs(double(frames) / s->sample_rate() - s->duration()) < 0.01);

	double start = 0;
	float sample[2];
	CHECK(s->read(sample, 1, start) == 0);
}

void a_song_without_a_loop_plays_once() {
	test::vgm_file file;
	file.with_loop = false;
	std::optional<stream> s = open(file.bytes());
	if (!s)
		return;
	CHECK(std::abs(s->duration() - 1) < 0.01);
	CHECK(std::abs(double(read(*s, 4 * s->sample_rate()).size() / 2) / s->sample_rate() - 1) < 0.01);
}

void the_song_sounds() {
	std::optional<stream> s = open(test::vgm_file().bytes());
	if (!s)
		return;
	std::vector<float> audio = read(*s, 4800);
	float loudest = 0;
	for (float sample : audio)
		loudest = std::max(loudest, std::abs(sample));
	CHECK(loudest > 0.01f);
}

void renders_at_the_rate_of_the_settings() {
	options settings;
	settings.rate = 1;
	std::optional<stream> s = open(test::vgm_file().bytes(), settings);
	if (!s)
		return;
	CHECK(s->sample_rate() == 44100);
	CHECK(std::abs(double(read(*s, 4 * 44100).size() / 2) / 44100 - 1) < 0.01);
}

void plays_a_compressed_file() {
	std::optional<stream> s = open(test::gzip_bytes(test::vgm_file().bytes()));
	if (!s)
		return;
	CHECK(std::abs(s->duration() - 1) < 0.01);
	CHECK(text(s->tags(), "Title") == "test song");
}

void describes_the_song() {
	std::optional<stream> s = open(test::vgm_file().bytes());
	if (!s)
		return;
	CHECK(text(s->tags(), "Title") == "test song");
	CHECK(text(s->file_info(), "Format") == "VGM 1.50");
	CHECK(text(s->info(), "Sound chip").find("SN76") != std::string::npos);
	CHECK(text(s->info(), "Loop") == "Yes");
}

void a_file_that_isnt_a_song_is_reported() {
	std::string error;
	CHECK(!stream::open(std::vector<uint8_t>(100, 0x41), {}, error));
	CHECK(error == "the file isn't a song libvgm can play, or it is cut short");
}

void seeks_to_a_second_and_back_from_the_end() {
	std::optional<stream> s = open(test::vgm_file().bytes());
	if (!s)
		return;
	s->seek(0.75);
	double start = 0;
	std::vector<float> block(2000);
	CHECK(s->read(block.data(), 1000, start) == 1000);
	CHECK(std::abs(start - 0.75) < 0.001);

	read(*s, 4 * s->sample_rate());
	s->seek(0);
	CHECK(s->read(block.data(), 1000, start) == 1000);
	CHECK(start == 0);
}

void repeat_plays_through_the_loop() {
	std::optional<stream> s = open(test::vgm_file().bytes());
	if (!s)
		return;
	s->set_repeat(true);
	std::vector<double> starts;
	size_t frames = read(*s, 4 * s->sample_rate(), &starts).size() / 2;
	CHECK(frames == 4 * s->sample_rate());

	// The times go back to the loop's start, which is half a second in
	CHECK(std::is_sorted(starts.begin(), starts.end()) == false);
	CHECK(*std::max_element(starts.begin(), starts.end()) < 1.001);
	double lowest_after_the_start = 1;
	for (size_t i = starts.size() / 4; i < starts.size(); i++)
		lowest_after_the_start = std::min(lowest_after_the_start, starts[i]);
	CHECK(lowest_after_the_start > 0.49);

	s->set_repeat(false);
	CHECK(read(*s, 4 * s->sample_rate()).size() / 2 < 4 * s->sample_rate());
}

void repeat_starts_a_song_without_a_loop_over() {
	test::vgm_file file;
	file.with_loop = false;
	std::optional<stream> s = open(file.bytes());
	if (!s)
		return;
	s->set_repeat(true);
	std::vector<double> starts;
	CHECK(read(*s, 3 * s->sample_rate(), &starts).size() / 2 == 3 * s->sample_rate());
	CHECK(std::is_sorted(starts.begin(), starts.end()) == false);
}

}

int main() {
	const test::test_case tests[] = {
		{"plays_a_song_to_its_end", plays_a_song_to_its_end},
		{"a_song_without_a_loop_plays_once", a_song_without_a_loop_plays_once},
		{"the_song_sounds", the_song_sounds},
		{"renders_at_the_rate_of_the_settings", renders_at_the_rate_of_the_settings},
		{"plays_a_compressed_file", plays_a_compressed_file},
		{"describes_the_song", describes_the_song},
		{"a_file_that_isnt_a_song_is_reported", a_file_that_isnt_a_song_is_reported},
		{"seeks_to_a_second_and_back_from_the_end", seeks_to_a_second_and_back_from_the_end},
		{"repeat_plays_through_the_loop", repeat_plays_through_the_loop},
		{"repeat_starts_a_song_without_a_loop_over", repeat_starts_a_song_without_a_loop_over},
	};
	return test::run_tests(tests);
}
