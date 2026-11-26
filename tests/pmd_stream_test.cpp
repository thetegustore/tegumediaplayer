// Streaming PMD songs: playing to the end, the K part's drums on the YM2608's rhythm sounds, the
// drum samples a song finds, seeks and repeat

#include "pmd/stream.hpp"

#include "support/check.hpp"
#include "support/pmd_file.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace tegu;
using namespace tegu::pmd;

namespace {

constexpr size_t drum_frames = 4410; // 100 ms at the drum samples' 44.1 kHz

// A folder with drum samples of a square wave that is never 0, and a song that hits the bass drum
// once and then plays on in silence
struct fixture {
	test::temporary_folder folder;
	std::vector<uint8_t> song;

	fixture() {
		std::vector<int16_t> samples(drum_frames);
		for (size_t i = 0; i < samples.size(); i++)
			samples[i] = i / 20 % 2 ? 12000 : -12000;
		test::write_drum_samples(folder.path, samples);
		test::pmd_file file;
		file.hits = {{0x0001, 96}};
		song = file.bytes();
	}

	std::optional<stream> open(const options& settings) const {
		std::string error;
		std::optional<stream> s = stream::open(song, folder.path, {}, settings, error);
		CHECK(s.has_value());
		return s;
	}
};

// Reads the frames in blocks, and the frame each block starts at
std::vector<float> read(stream& s, size_t frames, std::vector<uint64_t>* starts = nullptr) {
	std::vector<float> out(frames * 2);
	size_t done = 0;
	while (done < frames) {
		uint64_t start = 0;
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

std::string info(const stream& s, const char* name) {
	auto it = std::find_if(s.info().begin(), s.info().end(), [&](const info_line& line) { return line.first == name; });
	return it == s.info().end() ? std::string() : it->second;
}

void plays_a_song_to_its_end() {
	fixture f;
	std::optional<stream> s = f.open({});
	if (!s)
		return;
	CHECK(s->sample_rate() == 55466);
	CHECK(s->length() > drum_frames);
	CHECK(read(*s, size_t(s->length()) + 5000).size() == s->length() * 2);
	uint64_t start = 0;
	float sample[2];
	CHECK(s->read(sample, 1, start) == 0);
}

void a_file_that_isnt_a_pmd_song_is_reported() {
	fixture f;
	std::vector<uint8_t> bytes(100, 0x41);
	std::string error;
	CHECK(!stream::open(bytes, f.folder.path, {}, {}, error));
	CHECK(error == "the file isn't a PMD song, or it is cut short");
}

// The time from the first sound in the song's first half second to the last, or nothing in silence
std::optional<double> sounding_seconds(stream& s) {
	std::vector<float> audio = read(s, s.sample_rate() / 2);
	size_t first = audio.size(), last = 0;
	for (size_t i = 0; i < audio.size() / 2; i++) {
		if (std::abs(audio[i * 2]) > 0.001f) {
			first = std::min(first, i);
			last = i;
		}
	}
	if (first == audio.size())
		return std::nullopt;
	return double(last - first) / s.sample_rate();
}

// The K part's bass drum plays the bass drum sample, which lasts as long as the sample at each
// synthesis rate. PPS drums without a PPS file leave out the SSG drums, so the sample sounds alone.
void k_part_drums_play_the_rhythm_sounds_for_as_long_as_their_samples() {
	fixture f;
	for (int rate = 0; rate < 3; rate++) {
		options settings;
		settings.rate = rate;
		settings.pps_drums = true;
		std::optional<stream> s = f.open(settings);
		if (!s)
			return;
		std::optional<double> seconds = sounding_seconds(*s);
		CHECK(seconds && std::abs(*seconds - 0.1) < 0.003);
	}
}

void the_rhythm_sounds_can_be_left_out() {
	fixture f;
	options settings;
	settings.pps_drums = true;
	settings.rhythm_with_ssg_drums = false;
	std::optional<stream> s = f.open(settings);
	CHECK(s && !sounding_seconds(*s));
}

void the_song_finds_drum_samples_in_its_folder() {
	fixture f;
	std::optional<stream> s = f.open({});
	CHECK(s && info(*s, "Rhythm samples") == "WAV");

	test::temporary_folder empty;
	std::string error;
	std::optional<stream> without = stream::open(f.song, empty.path, {}, {}, error);
	CHECK(without && info(*without, "Rhythm samples") == "Missing");
}

// A folder the settings name comes before the song's
void the_folder_the_settings_name_comes_first() {
	fixture f;
	test::temporary_folder empty;
	std::string path = empty.path.string();
	options settings;
	settings.samples = path.c_str();
	std::optional<stream> s = f.open(settings);
	CHECK(s && info(*s, "Rhythm samples") == "Missing");
}

void a_seek_plays_on_from_there() {
	fixture f;
	std::optional<stream> s = f.open({});
	if (!s)
		return;
	s->seek(2000);
	std::vector<uint64_t> starts;
	read(*s, 2000, &starts);
	CHECK(starts == std::vector<uint64_t>({2000, 3000}));
}

// A song without a loop starts over after its end
void repeat_starts_a_song_without_a_loop_over() {
	fixture f;
	std::optional<stream> s = f.open({});
	if (!s)
		return;
	s->set_repeat(true);
	s->seek(s->length() - 500);
	std::vector<uint64_t> starts;
	read(*s, 1500, &starts);
	CHECK(starts.size() == 2 && starts[0] == s->length() - 500 && starts[1] == 0);
}

}

int main() {
	const test::test_case tests[] = {
		{"plays_a_song_to_its_end", plays_a_song_to_its_end},
		{"a_file_that_isnt_a_pmd_song_is_reported", a_file_that_isnt_a_pmd_song_is_reported},
		{"k_part_drums_play_the_rhythm_sounds_for_as_long_as_their_samples", k_part_drums_play_the_rhythm_sounds_for_as_long_as_their_samples},
		{"the_rhythm_sounds_can_be_left_out", the_rhythm_sounds_can_be_left_out},
		{"the_song_finds_drum_samples_in_its_folder", the_song_finds_drum_samples_in_its_folder},
		{"the_folder_the_settings_name_comes_first", the_folder_the_settings_name_comes_first},
		{"a_seek_plays_on_from_there", a_seek_plays_on_from_there},
		{"repeat_starts_a_song_without_a_loop_over", repeat_starts_a_song_without_a_loop_over},
	};
	return test::run_tests(tests);
}
