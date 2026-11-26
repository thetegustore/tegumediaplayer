#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of a four-channel ProTracker module with one pattern, for the tests to write. Its first
// channel plays a looping square wave from the first row, and the pattern ends after the rows, which
// last 0.12 seconds each at the module's default speed and tempo.
struct mod_file {
	int rows = 8;
	std::string title = "test song";

	std::vector<uint8_t> bytes() const {
		std::vector<uint8_t> data;
		auto add_text = [&](const std::string& text, size_t size) {
			for (size_t i = 0; i < size; i++)
				data.push_back(i < text.size() ? uint8_t(text[i]) : 0);
		};
		auto add_u16 = [&](unsigned value) {
			data.push_back(uint8_t(value >> 8));
			data.push_back(uint8_t(value));
		};

		constexpr unsigned sample_words = 32;
		add_text(title, 20);
		for (int i = 0; i < 31; i++) {
			add_text("", 22);
			add_u16(i == 0 ? sample_words : 0);
			data.push_back(0);                 // finetune
			data.push_back(i == 0 ? 64 : 0);   // volume
			add_u16(0);                        // loop start
			add_u16(i == 0 ? sample_words : 1); // loop length, where 1 is no loop
		}
		data.push_back(1);   // the order list's length
		data.push_back(127); // restart position
		for (int i = 0; i < 128; i++)
			data.push_back(0);
		add_text("M.K.", 4);

		// Pattern 0: the note on the first row, and a pattern break on the last row's second channel
		std::vector<uint8_t> pattern(64 * 4 * 4, 0);
		constexpr unsigned period = 428;
		pattern[0] = uint8_t(period >> 8);
		pattern[1] = uint8_t(period & 0xff);
		pattern[2] = 0x10; // sample 1
		size_t last_row = size_t(rows - 1);
		pattern[(last_row * 4 + 1) * 4 + 2] = 0x0d;
		data.insert(data.end(), pattern.begin(), pattern.end());

		for (unsigned i = 0; i < sample_words * 2; i++)
			data.push_back(i < sample_words ? 100 : 156); // 100 and -100 as signed bytes
		return data;
	}
};

}
