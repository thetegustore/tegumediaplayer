#include "ffmpeg/loop_points.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <string_view>

namespace tegu::ffmpeg_plugin {

namespace {

std::optional<int64_t> tag_number(const AVDictionary* tags, const char* name) {
	const AVDictionaryEntry* e = av_dict_get(tags, name, nullptr, 0);
	if (!e)
		return std::nullopt;
	std::string_view text = e->value;
	int64_t value = 0;
	auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (ec != std::errc() || end != text.data() + text.size() || value < 0)
		return std::nullopt;
	return value;
}

std::optional<loop_points> from_tags(const AVDictionary* tags) {
	std::optional<int64_t> start = tag_number(tags, "LOOPSTART");
	if (!start)
		return std::nullopt;
	if (std::optional<int64_t> end = tag_number(tags, "LOOPEND"))
		return loop_points{*start, *end};
	if (std::optional<int64_t> length = tag_number(tags, "LOOPLENGTH"))
		return loop_points{*start, *start + *length};
	return std::nullopt;
}

uint32_t le32(const uint8_t* p) {
	return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

uint32_t be32(const uint8_t* p) {
	return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | uint32_t(p[3]);
}

// The first loop of the smpl chunk, whose end is the last sample it plays
std::optional<loop_points> from_wav(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	uint8_t riff[12];
	if (!file.read(reinterpret_cast<char*>(riff), sizeof(riff)) || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0)
		return std::nullopt;
	for (;;) {
		uint8_t header[8];
		if (!file.read(reinterpret_cast<char*>(header), sizeof(header)))
			return std::nullopt;
		uint32_t size = le32(header + 4);
		if (std::memcmp(header, "smpl", 4) != 0) {
			file.seekg(std::streamoff(size) + std::streamoff(size & 1), std::ios::cur); // chunks are padded to an even size
			continue;
		}
		constexpr uint32_t loops_offset = 36;
		constexpr uint32_t loop_size = 24;
		uint8_t smpl[loops_offset + loop_size];
		if (size < sizeof(smpl) || !file.read(reinterpret_cast<char*>(smpl), sizeof(smpl)) || le32(smpl + 28) == 0)
			return std::nullopt;
		const uint8_t* loop = smpl + loops_offset;
		return loop_points{le32(loop + 8), int64_t(le32(loop + 12)) + 1};
	}
}

// The loop fields of version 3 and 4 headers, big-endian, whose end is the first sample after the loop
std::optional<loop_points> from_adx(const AVStream* audio) {
	const AVCodecParameters* par = audio->codecpar;
	const uint8_t* header = par->extradata;
	size_t size = size_t(std::max(par->extradata_size, 0));
	if (!header || size < 0x13)
		return std::nullopt;
	size_t flag = 0;
	if (header[0x12] == 3)
		flag = 0x18;
	else if (header[0x12] == 4)
		flag = 0x24;
	else
		return std::nullopt;
	size_t start = flag + 4;
	size_t end = flag + 12;
	if (size < end + 4 || be32(header + flag) == 0)
		return std::nullopt;
	return loop_points{be32(header + start), be32(header + end)};
}

}

std::optional<loop_points> find_loop_points(const AVFormatContext* ic, const AVStream* audio, const std::filesystem::path& path) {
	std::optional<loop_points> loop = from_tags(ic->metadata);
	if (!loop)
		loop = from_tags(audio->metadata);
	std::string_view format = ic->iformat->name;
	if (!loop && format == "wav")
		loop = from_wav(path);
	if (!loop && format == "adx")
		loop = from_adx(audio);
	if (loop && loop->start < loop->end)
		return loop;
	return std::nullopt;
}

}
