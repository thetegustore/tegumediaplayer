#include "organya/song.hpp"

#include "organya/byte_reader.hpp"
#include "organya/soundbank.hpp"

#include <algorithm>
#include <cstring>

// The layout follows organya.h by Strultz, which reads the files of every Organya version and of
// OrgMaker 3

namespace tegu::organya {

namespace {

// A text field of OrgMaker 3, which pads it with nulls
std::string text_field(std::span<const uint8_t> bytes) {
	auto end = std::find(bytes.begin(), bytes.end(), uint8_t(0));
	return std::string(bytes.begin(), end);
}

}

std::optional<song> read_song(std::span<const uint8_t> bytes) {
	byte_reader in(bytes);
	song result;

	// "Org-" and the version as two digits
	auto magic = in.take(6);
	if (in.cut_short() || std::memcmp(magic.data(), "Org-", 4) != 0)
		return std::nullopt;
	result.version = (magic[4] - '0') * 10 + (magic[5] - '0');
	if (result.version < 1 || result.version > 3)
		return std::nullopt;

	result.step_ms = uint16_t(std::max<uint32_t>(in.read(2), 1));
	result.beats = uint8_t(in.read(1));
	result.steps = uint8_t(in.read(1));
	result.repeat_start = int32_t(in.read(4));
	result.repeat_end = int32_t(in.read(4));

	std::array<size_t, channel_count> event_counts = {};
	for (size_t i = 0; i < channel_count; i++) {
		channel& c = result.channels[i];
		c.finetune = uint16_t(in.read(2));
		c.instrument = uint8_t(in.read(1));

		// Version 1 has the byte without the setting
		uint8_t pizzicato = uint8_t(in.read(1));
		c.pizzicato = result.version > 1 && pizzicato != 0;

		size_t instruments = i < melody_channels ? wave_count : drum_count;
		if (c.instrument >= instruments)
			c.instrument = 0;
		event_counts[i] = in.read(2);
	}
	if (in.cut_short())
		return std::nullopt;

	// Each channel's events come as columns: the positions, then the pitches, lengths, volumes and
	// pans
	for (size_t i = 0; i < channel_count; i++) {
		size_t count = event_counts[i];
		auto columns = in.take(count * 8);
		if (in.cut_short())
			return std::nullopt;

		byte_reader positions(columns.first(count * 4));
		std::vector<event>& events = result.channels[i].events;
		events.resize(count);
		for (size_t j = 0; j < count; j++) {
			event& e = events[j];
			e.position = int32_t(positions.read(4));
			e.pitch = columns[count * 4 + j];
			e.length = columns[count * 5 + j];
			e.volume = columns[count * 6 + j];
			e.pan = columns[count * 7 + j];

			// Values out of range, which no editor writes
			if (e.pitch >= 96 && e.pitch != unchanged)
				e.pitch = unchanged;
			if (e.length == 0)
				e.length = 1;
			if (e.pan > 12 && e.pan != unchanged)
				e.pan = default_pan;
		}
	}

	// OrgMaker 3 adds a block of text about the song: "OM3MD" and its version as a digit, the title,
	// author and version in fields of 32 bytes, then the comment up to a null. What is damaged of it
	// is left out without failing the song.
	if (!in.fits(6))
		return result;
	auto marker = in.take(6);
	if (std::memcmp(marker.data(), "OM3MD", 5) != 0 || (marker[5] != '1' && marker[5] != '2') || !in.fits(32 * 3))
		return result;
	result.title = text_field(in.take(32));
	result.author = text_field(in.take(32));
	result.song_version = text_field(in.take(32));
	auto rest = in.rest();
	auto comment_end = std::find(rest.begin(), rest.end(), uint8_t(0));
	if (comment_end != rest.end())
		result.comment = std::string(rest.begin(), comment_end);
	return result;
}

}
