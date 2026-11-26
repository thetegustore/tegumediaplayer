// Streaming MIDI songs through the synth with the General MIDI sound set of Windows: the frames
// blocks start at, the end after the notes fade, seeks that play on as if the song had played to
// there, and repeat at the loop points

#include "midi/sound_set.hpp"
#include "midi/stream.hpp"

#include "support/check.hpp"
#include "support/dls_file.hpp"
#include "support/midi_file.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace tegu;
using namespace tegu::midi;

namespace {

std::shared_ptr<const CDLSCollection> sound_set() {
	static std::shared_ptr<const CDLSCollection> loaded = [] {
		std::string error;
		std::shared_ptr<const CDLSCollection> s = load_sound_set(windows_sound_set(), {}, error);
		CHECK(s != nullptr);
		return s;
	}();
	return loaded;
}

// Four seconds of chords on a piano and strings, a quarter note of 0.5 s each, which loop from the
// second second on. The piano's notes start the ticks later.
std::shared_ptr<const song> make_song(uint32_t piano_ticks_later = 0) {
	test::midi_file file;
	file.tracks.resize(2);
	test::midi_file::track& piano = file.tracks[0];
	piano.add(piano_ticks_later, {0xC0, 0});
	for (int beat = 0; beat < 8; beat++) {
		uint8_t key = uint8_t(60 + beat % 5);
		piano.add(beat == 0 ? 0 : 240, {0x90, key, 100});
		piano.add(240, {0x80, key, 0});
	}
	test::midi_file::track& strings = file.tracks[1];
	strings.add(0, {0xC1, 48});
	strings.add(0, {0x91, 48, 90});
	strings.add(1920, {0xB1, 111, 0});
	strings.add(0, {0x81, 48, 0});
	strings.add(0, {0x91, 55, 90});
	strings.add(1920, {0x81, 55, 0});
	std::string error;
	std::optional<song> s = read_song(file.bytes(), error);
	CHECK(s.has_value());
	return std::make_shared<const song>(std::move(*s));
}

stream make_stream(const options& o = {}) {
	return stream(make_song(), sound_set(), o);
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

float loudest(const std::vector<float>& samples) {
	float most = 0;
	for (float s : samples)
		most = std::max(most, std::abs(s));
	return most;
}

void blocks_start_where_the_one_before_ended() {
	stream s = make_stream();
	std::vector<uint64_t> starts;
	CHECK(loudest(read(s, 5000, &starts)) > 0.01f);
	CHECK(starts == std::vector<uint64_t>({0, 1000, 2000, 3000, 4000}));
}

// The strings fade after the song's end at 4 s, which no tail cuts short at once
void ends_after_the_notes_fade_or_the_tail() {
	stream s = make_stream();
	CHECK(s.length() > 4 * sample_rate && s.length() < 14 * sample_rate);
	CHECK(read(s, size_t(s.length()) + 10000).size() == s.length() * 2);
}

void a_seek_plays_on_as_if_the_song_had_played_there() {
	const uint64_t at = 2 * sample_rate + 1234;
	stream straight = make_stream();
	std::vector<float> all = read(straight, at + 20000);
	std::vector<float> expected(all.begin() + at * 2, all.end());

	stream seeked = make_stream();
	seeked.seek(at);
	CHECK(read(seeked, 20000) == expected);
	seeked.seek(at + 50000);
	seeked.seek(at);
	CHECK(read(seeked, 20000) == expected);
}

// Messages snap to the 10 ms passes of the audio engine unless their timing is exact. Five ticks
// later, the piano's notes fall between passes.
void exact_timing_changes_the_sound() {
	options exact;
	exact.exact_timing = true;
	stream snapped(make_song(5), sound_set(), {});
	stream precise(make_song(5), sound_set(), exact);
	CHECK(read(snapped, 30000) != read(precise, 30000));
}

// After the end at 4 s the song goes on at the loop start at 2 s, and its notes carry on sounding
void repeat_goes_on_from_the_loop_start() {
	stream s = make_stream();
	s.set_repeat(true);
	std::vector<uint64_t> starts;
	std::vector<float> samples = read(s, 6 * sample_rate, &starts);
	CHECK(samples.size() == 6 * sample_rate * 2);
	auto jump = std::find(starts.begin(), starts.end(), 2 * sample_rate);
	CHECK(jump != starts.end() && jump != starts.begin());
	if (jump == starts.end() || jump == starts.begin())
		return;
	CHECK(*std::prev(jump) < 4 * sample_rate && *std::prev(jump) + 1000 >= 4 * sample_rate);

	// No silence at the jump
	size_t at = size_t(4 * sample_rate);
	std::vector<float> around(samples.begin() + (at - 500) * 2, samples.begin() + (at + 500) * 2);
	CHECK(loudest(around) > 0.01f);
}

// A sound set of one instrument, written to the folder
std::filesystem::path write_sound_set(const test::temporary_folder& folder, const test::dls_file& dls) {
	std::vector<uint8_t> bytes = dls.bytes();
	std::filesystem::path path = folder.path / L"sound_set.dls";
	test::write_text(path, std::string(bytes.begin(), bytes.end()));
	return path;
}

// How loud a second of key 60 on the channel plays through the sound set with the options
float note_level(const std::shared_ptr<const CDLSCollection>& set, uint8_t channel, const options& o) {
	test::midi_file file;
	file.tracks.resize(1);
	file.tracks[0].add(0, {uint8_t(0x90 | channel), 60, 100});
	file.tracks[0].add(960, {uint8_t(0x80 | channel), 60, 0});
	std::string error;
	std::optional<song> s = read_song(file.bytes(), error);
	CHECK(s.has_value());
	if (!s)
		return 0;
	stream st(std::make_shared<const song>(std::move(*s)), set, o);
	return loudest(read(st, 10000));
}

// The synth of Windows refuses such a sound set, which the default articulation plays
void an_instrument_without_articulation_plays_with_the_default_articulation() {
	test::temporary_folder folder;
	std::filesystem::path path = write_sound_set(folder, {.connections = 0});
	std::string error;
	CHECK(load_sound_set(path, {}, error) == nullptr);

	options o;
	o.default_articulation = true;
	std::shared_ptr<const CDLSCollection> set = load_sound_set(path, synth_compatibility(o), error);
	CHECK(set != nullptr);
	if (set)
		CHECK(note_level(set, 0, o) > 0.01f);
}

// A sound set whose only drum kit is in bank LSB 1 leaves channel 10 silent in the synth of
// Windows, which plays it with the drum kits from other banks
void drum_kits_from_other_banks_play_on_the_drum_channel() {
	test::temporary_folder folder;
	std::filesystem::path path = write_sound_set(folder, {.bank = 0x80000001, .connections = 1});
	std::string error;
	std::shared_ptr<const CDLSCollection> set = load_sound_set(path, {}, error);
	CHECK(set != nullptr);
	if (!set)
		return;
	CHECK(note_level(set, 9, {}) == 0);

	options o;
	o.any_drum_kit = true;
	CHECK(note_level(set, 9, o) > 0.01f);
}

void a_seek_past_the_loop_end_goes_past_the_loop_start() {
	stream s = make_stream();
	s.set_repeat(true);
	s.seek(4 * sample_rate + 100);
	std::vector<uint64_t> starts;
	read(s, 1000, &starts);
	CHECK(starts == std::vector<uint64_t>({2 * sample_rate + 100}));
}

}

int main() {
	const test::test_case tests[] = {
		{"blocks_start_where_the_one_before_ended", blocks_start_where_the_one_before_ended},
		{"ends_after_the_notes_fade_or_the_tail", ends_after_the_notes_fade_or_the_tail},
		{"a_seek_plays_on_as_if_the_song_had_played_there", a_seek_plays_on_as_if_the_song_had_played_there},
		{"exact_timing_changes_the_sound", exact_timing_changes_the_sound},
		{"repeat_goes_on_from_the_loop_start", repeat_goes_on_from_the_loop_start},
		{"a_seek_past_the_loop_end_goes_past_the_loop_start", a_seek_past_the_loop_end_goes_past_the_loop_start},
		{"an_instrument_without_articulation_plays_with_the_default_articulation", an_instrument_without_articulation_plays_with_the_default_articulation},
		{"drum_kits_from_other_banks_play_on_the_drum_channel", drum_kits_from_other_banks_play_on_the_drum_channel},
	};
	return test::run_tests(tests);
}
