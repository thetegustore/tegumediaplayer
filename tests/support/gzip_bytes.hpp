#pragma once

#include <zlib.h>

#include <cstdint>
#include <vector>

namespace tegu::test {

// The bytes as a gzip file
inline std::vector<uint8_t> gzip_bytes(std::vector<uint8_t> plain) {
	z_stream stream = {};
	deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY);
	std::vector<uint8_t> packed(deflateBound(&stream, uLong(plain.size())));
	stream.next_in = plain.data();
	stream.avail_in = uInt(plain.size());
	stream.next_out = packed.data();
	stream.avail_out = uInt(packed.size());
	deflate(&stream, Z_FINISH);
	packed.resize(stream.total_out);
	deflateEnd(&stream);
	return packed;
}

}
