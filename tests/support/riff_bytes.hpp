#pragma once

#include <cstdint>
#include <string>

namespace tegu::test {

// Little-endian values and RIFF chunks, appended to the bytes of a file the tests write

inline void append_u16(std::string& out, uint32_t value) {
	out.push_back(char(value));
	out.push_back(char(value >> 8));
}

inline void append_u32(std::string& out, uint32_t value) {
	append_u16(out, value);
	append_u16(out, value >> 16);
}

// A chunk with the four-character id, padded to an even size
inline std::string riff_chunk(const char* id, const std::string& body) {
	std::string out(id, 4);
	append_u32(out, uint32_t(body.size()));
	out += body;
	if (body.size() & 1)
		out.push_back('\0');
	return out;
}

// A RIFF or LIST chunk of the four-character type
inline std::string riff_list(const char* id, const char* type, const std::string& body) {
	return riff_chunk(id, std::string(type, 4) + body);
}

}
