#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tegu {

// A picture for an exported file to carry, in one of the formats the containers take
struct export_cover {
	enum class type { png, jpeg };

	type kind = type::png;
	std::vector<uint8_t> bytes;
	int width = 0;
	int height = 0;
};

// What an exported file keeps of its source
struct export_metadata {
	// The tags with the names FFmpeg's muxers know, such as "title" and "artist", and UTF-8 values
	std::vector<std::pair<std::string, std::string>> tags;
	std::optional<export_cover> cover;
};

// The audio an export reads, decoded to interleaved 32-bit float samples at the rate and with the
// channels of the source
class pcm_source {
public:
	struct format {
		int sample_rate = 0;
		int channels = 0;
		uint32_t channel_mask = 0; // speaker positions as in WAVEFORMATEXTENSIBLE, 0 for the default layout of the count
	};

	virtual ~pcm_source() = default;

	virtual format pcm_format() const = 0;

	// In seconds, NAN while unknown
	virtual double duration() const = 0;

	virtual const export_metadata& metadata() const = 0;

	// Reads up to the frames and sets how many it read, which is 0 only at the end. Returns false
	// when the source failed, with the reason in error().
	virtual bool read(float* out, size_t frames, size_t& read) = 0;

	virtual std::string error() const = 0;
};

}
