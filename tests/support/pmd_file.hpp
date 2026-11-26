#pragma once

#include "support/riff_bytes.hpp"
#include "support/temporary_folder.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of a PMD song whose only part is the K part, which plays one rhythm pattern of drum hits
// once, for the tests to write
struct pmd_file {
	struct hit {
		uint16_t drums = 0x0001; // the K part's drums, as bits from 0x0001 for the bass drum
		uint8_t ticks = 48;      // to the next hit
	};
	std::vector<hit> hits;

	std::vector<uint8_t> bytes() const {
		// The offsets are from the byte after the version, to 6 FM parts, 3 SSG parts, the ADPCM
		// part, the K part and the table of rhythm patterns
		constexpr uint32_t empty_part = 24;
		constexpr uint32_t k_part = 25;
		constexpr uint32_t pattern_table = 27;
		constexpr uint32_t pattern = 29;
		std::string data;
		for (int i = 0; i < 10; i++)
			append_u16(data, empty_part);
		append_u16(data, k_part);
		append_u16(data, pattern_table);
		data += '\x80';
		data += {'\x00', '\x80'}; // pattern 0, then the end of the part
		append_u16(data, pattern);
		for (const hit& h : hits) {
			data.push_back(char(0x80 | h.drums >> 8));
			data.push_back(char(h.drums));
			data.push_back(char(h.ticks));
		}
		data += '\xFF';

		std::string file = '\0' + data; // the version
		return std::vector<uint8_t>(file.begin(), file.end());
	}
};

// Writes the six drum samples of the YM2608's rhythm sounds into the folder, as 44.1 kHz mono 16-bit
// WAV files that each hold the samples
inline void write_drum_samples(const std::filesystem::path& folder, const std::vector<int16_t>& samples) {
	std::string fmt;
	append_u16(fmt, 1); // PCM
	append_u16(fmt, 1);
	append_u32(fmt, 44100);
	append_u32(fmt, 88200);
	append_u16(fmt, 2);
	append_u16(fmt, 16);
	std::string data;
	for (int16_t sample : samples)
		append_u16(data, uint16_t(sample));
	std::string file = riff_list("RIFF", "WAVE", riff_chunk("fmt ", fmt) + riff_chunk("data", data));
	for (const wchar_t* name : {L"bd", L"sd", L"top", L"hh", L"tom", L"rim"})
		write_text(folder / (std::wstring(L"2608_") + name + L".wav"), file);
}

}
