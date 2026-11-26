#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of an Organya song file, for the tests to write
struct org_file {
	struct note {
		int32_t position = 0;
		uint8_t pitch = 0xFF;
		uint8_t length = 1;
		uint8_t volume = 0xFF;
		uint8_t pan = 0xFF;
	};

	struct channel {
		uint16_t finetune = 1000;
		uint8_t instrument = 0;
		uint8_t pizzicato = 0;
		std::vector<note> notes;
	};

	int version = 2;
	uint16_t step_ms = 100;
	uint8_t beats = 4;
	uint8_t steps = 4;
	int32_t repeat_start = 0;
	int32_t repeat_end = 16;
	std::array<channel, 16> channels;

	// Text of OrgMaker 3, written when the title isn't empty
	std::string title, author, song_version, comment;

	std::vector<uint8_t> bytes() const {
		std::vector<uint8_t> out;
		auto put = [&](uint32_t value, int size) {
			for (int i = 0; i < size; i++)
				out.push_back(uint8_t(value >> (8 * i)));
		};
		auto put_text = [&](const std::string& text, size_t size) {
			for (size_t i = 0; i < size; i++)
				out.push_back(i < text.size() ? uint8_t(text[i]) : 0);
		};

		put_text("Org-0" + std::to_string(version), 6);
		put(step_ms, 2);
		put(beats, 1);
		put(steps, 1);
		put(uint32_t(repeat_start), 4);
		put(uint32_t(repeat_end), 4);
		for (const channel& c : channels) {
			put(c.finetune, 2);
			put(c.instrument, 1);
			put(c.pizzicato, 1);
			put(uint32_t(c.notes.size()), 2);
		}
		for (const channel& c : channels) {
			for (const note& n : c.notes)
				put(uint32_t(n.position), 4);
			for (const note& n : c.notes)
				put(n.pitch, 1);
			for (const note& n : c.notes)
				put(n.length, 1);
			for (const note& n : c.notes)
				put(n.volume, 1);
			for (const note& n : c.notes)
				put(n.pan, 1);
		}
		if (!title.empty()) {
			put_text("OM3MD2", 6);
			put_text(title, 32);
			put_text(author, 32);
			put_text(song_version, 32);
			put_text(comment, comment.size() + 1);
			put(0, 1);
		}
		return out;
	}
};

}
