#pragma once

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of a standard MIDI file, for the tests to write
struct midi_file {
	struct track {
		std::vector<uint8_t> data;
		uint32_t end_delta = 0; // ticks from the last event to the end of the track

		// An event the ticks after the one before, with its status byte
		void add(uint32_t delta, std::initializer_list<uint8_t> bytes) {
			put_number(delta);
			data.insert(data.end(), bytes);
		}

		void add_meta(uint32_t delta, uint8_t type, const std::string& text) {
			add(delta, {0xFF, type});
			put_number(uint32_t(text.size()));
			data.insert(data.end(), text.begin(), text.end());
		}

		void add_tempo(uint32_t delta, uint32_t microseconds_per_quarter) {
			add(delta, {0xFF, 0x51, 3, uint8_t(microseconds_per_quarter >> 16), uint8_t(microseconds_per_quarter >> 8), uint8_t(microseconds_per_quarter)});
		}

		void put_number(uint32_t value) {
			uint8_t bytes[5];
			int count = 0;
			do {
				bytes[count++] = uint8_t(value & 0x7F);
				value >>= 7;
			} while (value);
			while (count > 0) {
				count--;
				data.push_back(uint8_t(bytes[count] | (count > 0 ? 0x80 : 0)));
			}
		}
	};

	uint16_t format = 1;
	uint16_t division = 480; // ticks a quarter note
	std::vector<track> tracks;
	bool riff = false; // wrapped in a RIFF RMID file

	std::vector<uint8_t> bytes() const {
		std::vector<uint8_t> out;
		auto put = [&](uint32_t value, int size) {
			for (int i = size - 1; i >= 0; i--)
				out.push_back(uint8_t(value >> (8 * i)));
		};
		out.insert(out.end(), {'M', 'T', 'h', 'd'});
		put(6, 4);
		put(format, 2);
		put(uint32_t(tracks.size()), 2);
		put(division, 2);
		for (const track& t : tracks) {
			track ended = t;
			ended.add(t.end_delta, {0xFF, 0x2F, 0x00});
			out.insert(out.end(), {'M', 'T', 'r', 'k'});
			put(uint32_t(ended.data.size()), 4);
			out.insert(out.end(), ended.data.begin(), ended.data.end());
		}
		if (!riff)
			return out;

		std::vector<uint8_t> wrapped;
		auto put_le = [&](uint32_t value) {
			for (int i = 0; i < 4; i++)
				wrapped.push_back(uint8_t(value >> (8 * i)));
		};
		wrapped.insert(wrapped.end(), {'R', 'I', 'F', 'F'});
		put_le(uint32_t(out.size() + 12 + (out.size() & 1)));
		wrapped.insert(wrapped.end(), {'R', 'M', 'I', 'D', 'd', 'a', 't', 'a'});
		put_le(uint32_t(out.size()));
		wrapped.insert(wrapped.end(), out.begin(), out.end());
		if (out.size() & 1)
			wrapped.push_back(0);
		return wrapped;
	}
};

}
