#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace tegu::organya {

// Reads little-endian values and runs of bytes from the start of the bytes on. A read past their
// end gives 0 or no bytes, and the reader then counts as cut short.
class byte_reader {
public:
	explicit byte_reader(std::span<const uint8_t> bytes) : m_bytes(bytes) {}

	bool fits(size_t size) const { return size <= m_bytes.size() - m_offset; }
	bool cut_short() const { return m_short; }

	// The bytes not read yet
	std::span<const uint8_t> rest() const { return m_bytes.subspan(m_offset); }

	// An unsigned value of 1 to 4 bytes
	uint32_t read(size_t size) {
		std::span<const uint8_t> bytes = take(size);
		uint32_t value = 0;
		for (size_t i = 0; i < bytes.size(); i++)
			value |= uint32_t(bytes[i]) << (8 * i);
		return value;
	}

	std::span<const uint8_t> take(size_t size) {
		if (!fits(size)) {
			m_offset = m_bytes.size();
			m_short = true;
			return {};
		}
		auto taken = m_bytes.subspan(m_offset, size);
		m_offset += size;
		return taken;
	}

private:
	std::span<const uint8_t> m_bytes;
	size_t m_offset = 0;
	bool m_short = false;
};

}
