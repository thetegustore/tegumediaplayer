#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tegu::midi {

// A message for the synth at a time of the song
struct event {
	// The time, which divided by song::time_divisor is microseconds from the start
	uint64_t time = 0;

	// A short message packed as midiOutShortMsg takes it, or 0 for a system exclusive message
	uint32_t message = 0;

	// Where a system exclusive message's bytes are in song::sysex, starting with F0
	uint32_t sysex_offset = 0;
	uint32_t sysex_size = 0;

	bool is_note_off() const;
};

// A standard MIDI file, with the messages of all its tracks in one list in the order they play
struct song {
	int format = 0; // 0, 1 or 2
	int track_count = 0;
	uint16_t division = 0; // the header's time division, as the file has it
	bool riff = false;     // wrapped in a RIFF RMID file

	std::vector<event> events;
	std::vector<uint8_t> sysex;
	uint32_t time_divisor = 1;

	// Where the last track ends, which is the end of its last event or later
	uint64_t end = 0;

	// What repeat plays over and over. Without loop points in the file, the whole song.
	uint64_t loop_start = 0;
	uint64_t loop_end = 0;

	// The file's text, in the code page it was written in
	std::string title;     // the first track's name
	std::string copyright; // the first copyright notice

	// The time as a frame at the rate, rounded down
	uint64_t frame(uint64_t time, uint32_t rate) const;
};

// The song in a standard MIDI file or a RIFF RMID file, or nothing after setting the reason when
// the bytes aren't one the synth can play.
//
// Format 2 files play their tracks one after the other. The loop points are the first control
// change 111, as RPG Maker writes it, or a marker named loopStart, and a marker named loopEnd.
std::optional<song> read_song(std::span<const uint8_t> bytes, std::string& error);

}
