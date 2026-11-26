#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of a VGM file with one SN76489 tone, for the tests to write. The tone starts at the
// beginning, and the file waits for the intro, then for the loop, and ends. A file with a loop
// returns to the loop's start after its end. Its tags are those of a GD3 block.
struct vgm_file {
	double intro = 0.5;
	double loop = 0.5;
	bool with_loop = true;
	std::string title = "test song";

	std::vector<uint8_t> bytes() const {
		constexpr unsigned sample_rate = 44100; // the rate of a VGM's waits
		std::vector<uint8_t> data(0x40, 0);
		auto set_u32 = [&](size_t at, uint32_t value) {
			for (int i = 0; i < 4; i++)
				data[at + i] = uint8_t(value >> (8 * i));
		};
		auto wait = [&](double seconds) {
			uint32_t samples = uint32_t(seconds * sample_rate);
			data.insert(data.end(), {0x61, uint8_t(samples), uint8_t(samples >> 8)});
		};

		// The tone's pitch and volume
		data.insert(data.end(), {0x50, 0x8E, 0x50, 0x0F, 0x50, 0x90});
		wait(intro);
		size_t loop_at = data.size();
		wait(loop);
		data.push_back(0x66);

		// The GD3 block holds the tags as UTF-16 strings, English and Japanese of each
		size_t gd3_at = data.size();
		std::vector<uint8_t> strings;
		for (const std::string& text : {title, std::string(), std::string(), std::string(), std::string(), std::string(), std::string(),
				std::string(), std::string(), std::string(), std::string()}) {
			for (char c : text) {
				strings.push_back(uint8_t(c));
				strings.push_back(0);
			}
			strings.insert(strings.end(), {0, 0});
		}
		data.insert(data.end(), {'G', 'd', '3', ' ', 0, 1, 0, 0});
		for (int i = 0; i < 4; i++)
			data.push_back(uint8_t(strings.size() >> (8 * i)));
		data.insert(data.end(), strings.begin(), strings.end());

		data[0] = 'V';
		data[1] = 'g';
		data[2] = 'm';
		data[3] = ' ';
		set_u32(0x04, uint32_t(data.size() - 4));
		set_u32(0x08, 0x150);
		set_u32(0x0C, 3579545); // the SN76489's clock
		set_u32(0x14, uint32_t(gd3_at - 0x14));
		set_u32(0x18, uint32_t((intro + loop) * sample_rate));
		if (with_loop) {
			set_u32(0x1C, uint32_t(loop_at - 0x1C));
			set_u32(0x20, uint32_t(loop * sample_rate));
		}
		set_u32(0x24, 60);
		data[0x28] = 0x09; // the noise feedback pattern
		data[0x2A] = 16;   // and shift register width
		set_u32(0x34, 0x0C);
		return data;
	}
};

}
