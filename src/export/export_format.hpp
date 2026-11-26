#pragma once

#include "util/ui_string.hpp"

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tegu {

// What a quality choice sets
enum class quality_kind {
	bit_depth,   // the depth of each sample, with 32 for 32-bit floating point
	bit_rate,    // in kilobits per second
	quality,     // the encoder's own quality scale, where more is better
	lame_vbr,    // LAME's variable bit rate scale, where less is better
};

struct quality_choice {
	quality_kind kind;
	int value;
};

// How to set up the FFmpeg encoder for a quality choice
struct encoder_setup {
	std::string encoder; // FFmpeg's name for it
	int bits = 0;        // of each sample of an encoder for samples of a depth, 32 for floating point
	int bit_rate = 0;    // in bits per second, 0 for the encoder's own
	int quality = -1;    // for the encoder's quality scale, -1 for none
	std::vector<std::pair<std::string, std::string>> options;       // the encoder's own
	std::vector<std::pair<std::string, std::string>> muxer_options; // the container's own
};

// What a format holds, apart from how it encodes
struct export_format_info {
	std::string_view id;           // in the settings file, such as "flac"
	string_id name;
	std::wstring_view extension;   // without the dot
	std::string_view muxer;        // FFmpeg's name for the container
	std::span<const quality_choice> qualities;
	size_t default_quality;        // an index into the qualities
	bool holds_tags;
	bool holds_cover;
};

// A file format audio exports to. Each format has its own file, and export_formats() lists them.
class export_format {
public:
	explicit export_format(export_format_info info) : m_info(info) {}
	virtual ~export_format() = default;

	const export_format_info& info() const { return m_info; }

	// How the encoder works for the quality
	virtual encoder_setup setup(const quality_choice& quality) const = 0;

private:
	export_format_info m_info;
};

// All the formats, in the order the export window lists them
std::span<const export_format* const> export_formats();

// The format with the ID, or null for an ID that is none
const export_format* find_export_format(std::string_view id);

// The sample rates in Hz, from a list of usual ones, that the format's encoder takes
std::vector<int> export_sample_rates(const export_format& format);

// The most channels the format's encoder takes
int export_max_channels(const export_format& format);

}
