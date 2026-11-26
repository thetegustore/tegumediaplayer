#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tegu::organya {

inline constexpr size_t melody_channels = 8;
inline constexpr size_t drum_channels = 8;
inline constexpr size_t channel_count = melody_channels + drum_channels;

// An event's pitch, volume or pan that leaves the channel's as it is
inline constexpr uint8_t unchanged = 0xFF;

inline constexpr uint8_t default_volume = 200;
inline constexpr uint8_t default_pan = 6;

// What happens on a channel at a step of the song
struct event {
	int32_t position = 0; // the step
	uint8_t pitch = unchanged;  // 0 to 95, a note that starts here, from C of the lowest octave
	uint8_t length = 1;         // steps the note sounds for
	uint8_t volume = unchanged; // 0 to 254
	uint8_t pan = unchanged;    // 0 for the left side only to 12 for the right side only
};

struct channel {
	uint8_t instrument = 0;   // a wave for a melody channel, a drum for a drum channel
	uint16_t finetune = 1000; // added to the frequency of the melody channel's notes, less 1000
	bool pizzicato = false;   // the melody channel's notes play once instead of sustaining
	std::vector<event> events; // in the order of their steps
};

// An Organya song, the format of .org files
struct song {
	int version = 1;      // of the format, from 1 to 3
	uint16_t step_ms = 1; // the length of a step in milliseconds
	uint8_t beats = 4;    // beats in a bar, which only the editor uses
	uint8_t steps = 4;    // steps in a beat, which only the editor uses
	int32_t repeat_start = 0; // the step the song goes back to at its end
	int32_t repeat_end = 0;   // the step the song ends at
	std::array<channel, channel_count> channels;

	// What OrgMaker 3 keeps about the song, empty when the file doesn't hold it
	std::string title;
	std::string author;
	std::string song_version;
	std::string comment;
};

// Reads a song from the bytes of a .org file. Returns nothing when they aren't an Organya song or
// are cut short.
std::optional<song> read_song(std::span<const uint8_t> bytes);

}
