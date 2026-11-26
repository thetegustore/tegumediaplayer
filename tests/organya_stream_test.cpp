// Streaming Organya songs: the frames blocks start at, and seeks that play on as if the song had
// played to there

#include "organya/stream.hpp"

#include "support/check.hpp"
#include "support/org_file.hpp"
#include "support/run.hpp"

#include <vector>

using namespace tegu;
using namespace tegu::organya;

namespace {

constexpr uint64_t frames_per_step = 4800; // at the org_file's 100 ms steps

// 8 seconds of notes that sound across many steps, so a seek lands in the middle of some, and with
// drums
stream make_stream() {
	test::org_file file;
	file.repeat_start = 16;
	file.repeat_end = 80;
	for (int32_t step = 0; step < 80; step += 3)
		file.channels[0].notes.push_back({step, uint8_t(30 + step % 24), 5, uint8_t(120 + step), uint8_t(step % 13)});
	for (int32_t step = 1; step < 80; step += 7)
		file.channels[3].notes.push_back({step, uint8_t(50 + step % 12), 9, 200, 6});
	for (int32_t step = 0; step < 80; step += 2)
		file.channels[8].notes.push_back({step, 30, 1, 200, 6});
	std::optional<song> s = read_song(file.bytes());
	CHECK(s.has_value());
	return stream(std::make_shared<const song>(std::move(*s)), builtin_soundbank(), {});
}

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

void blocks_start_where_the_one_before_ended() {
	stream s = make_stream();
	std::vector<uint64_t> starts;
	read(s, 5000, &starts);
	CHECK(starts == std::vector<uint64_t>({0, 1000, 2000, 3000, 4000}));
}

void a_seek_plays_on_as_if_the_song_had_played_there() {
	const uint64_t at = 5 * 48000 + 1234;
	stream straight = make_stream();
	std::vector<float> all = read(straight, at + 20000);
	std::vector<float> expected(all.begin() + at * 2, all.end());

	stream seeked = make_stream();
	seeked.seek(at);
	CHECK(read(seeked, 20000) == expected);

	// Back to the same place from further on, from the snapshots the first seek kept
	seeked.seek(at + 50000);
	seeked.seek(at);
	CHECK(read(seeked, 20000) == expected);
}

void a_seek_keeps_repeat() {
	stream s = make_stream();
	s.set_repeat(true);
	s.seek(s.length() - 100);
	std::vector<uint64_t> starts;
	read(s, 300, &starts);
	CHECK(starts.size() >= 2 && starts[0] == s.length() - 100 && starts[1] == 16 * frames_per_step);
}

void a_seek_to_the_end_with_repeat_goes_to_the_repeat_start() {
	stream s = make_stream();
	s.set_repeat(true);
	s.seek(s.length());
	std::vector<uint64_t> starts;
	read(s, 100, &starts);
	CHECK(!starts.empty() && starts[0] == 16 * frames_per_step);
}

void a_seek_to_the_end_without_repeat_ends() {
	stream s = make_stream();
	s.seek(s.length() + 1000);
	CHECK(read(s, 100).empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"blocks_start_where_the_one_before_ended", blocks_start_where_the_one_before_ended},
		{"a_seek_plays_on_as_if_the_song_had_played_there", a_seek_plays_on_as_if_the_song_had_played_there},
		{"a_seek_keeps_repeat", a_seek_keeps_repeat},
		{"a_seek_to_the_end_with_repeat_goes_to_the_repeat_start", a_seek_to_the_end_with_repeat_goes_to_the_repeat_start},
		{"a_seek_to_the_end_without_repeat_ends", a_seek_to_the_end_without_repeat_ends},
	};
	return test::run_tests(tests);
}
