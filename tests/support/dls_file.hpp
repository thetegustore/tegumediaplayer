#pragma once

#include "support/riff_bytes.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tegu::test {

// The bytes of a DLS sound set of one instrument, with one region over all keys that loops a square
// wave, for the tests to write
struct dls_file {
	uint32_t bank = 0; // as the instrument's header has it, with 0x80000000 for a drum kit
	uint32_t program = 0;

	// Whether the region holds an articulation list, and the connections that list holds
	bool articulation = true;
	uint32_t connections = 0;

	std::vector<uint8_t> bytes() const {
		auto u16 = append_u16;
		auto u32 = append_u32;
		auto chunk = riff_chunk;
		auto list = riff_list;

		// Each connection sets the volume envelope's sustain level to full
		std::string art1;
		u32(art1, 8);
		u32(art1, connections);
		for (uint32_t i = 0; i < connections; i++) {
			u16(art1, 0);      // no source
			u16(art1, 0);      // no control
			u16(art1, 0x020A); // the volume envelope's sustain level
			u16(art1, 0);
			u32(art1, 1000u << 16);
		}

		const uint32_t samples = 100;
		std::string wsmp;
		u32(wsmp, 20);
		u16(wsmp, 60); // unity note
		u16(wsmp, 0);
		u32(wsmp, 0);
		u32(wsmp, 0);
		u32(wsmp, 1); // one loop over the whole wave
		u32(wsmp, 16);
		u32(wsmp, 0);
		u32(wsmp, 0);
		u32(wsmp, samples);

		std::string rgnh;
		u16(rgnh, 0);
		u16(rgnh, 127);
		u16(rgnh, 0);
		u16(rgnh, 127);
		u16(rgnh, 0);
		u16(rgnh, 0);
		std::string wlnk;
		u16(wlnk, 0);
		u16(wlnk, 0);
		u32(wlnk, 1); // the left channel
		u32(wlnk, 0); // the first cue
		std::string region = chunk("rgnh", rgnh) + chunk("wsmp", wsmp) + chunk("wlnk", wlnk);
		if (articulation)
			region += list("LIST", "lart", chunk("art1", art1));

		std::string insh;
		u32(insh, 1);
		u32(insh, bank);
		u32(insh, program);
		std::string instrument = list("LIST", "ins ", chunk("insh", insh) + list("LIST", "lrgn", list("LIST", "rgn ", region)));

		std::string fmt;
		u16(fmt, 1); // PCM
		u16(fmt, 1);
		u32(fmt, 22050);
		u32(fmt, 44100);
		u16(fmt, 2);
		u16(fmt, 16);
		std::string data;
		for (uint32_t i = 0; i < samples; i++)
			u16(data, i < samples / 2 ? 0x2000 : 0xE000);
		std::string wave = list("LIST", "wave", chunk("fmt ", fmt) + chunk("data", data));

		std::string colh;
		u32(colh, 1);
		std::string ptbl;
		u32(ptbl, 8);
		u32(ptbl, 1);
		u32(ptbl, 0); // the first wave of the pool
		std::string body = chunk("colh", colh) + list("LIST", "lins", instrument) + chunk("ptbl", ptbl) + list("LIST", "wvpl", wave);
		std::string file = list("RIFF", "DLS ", body);
		return std::vector<uint8_t>(file.begin(), file.end());
	}
};

}
