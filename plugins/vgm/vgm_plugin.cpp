// The VGM plugin, which plays the logs of video game sound chips, such as .vgm, .vgz, .s98, .dro and
// .gym files, with libvgm

#include "vgm/stream.hpp"

#include "util/file_bytes.hpp"
#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace tegu::vgm {

namespace {

struct open_song {
	stream audio;
	std::vector<float> samples = std::vector<float>(block_frames * 2);
};

void* open(const tegu::host* host, const char* path, tegu_media* media) {
	auto fail = [&](const std::string& message) -> void* {
		host->error(message);
		return nullptr;
	};
	const auto* settings = static_cast<const options*>(host->settings());

	std::optional<std::vector<uint8_t>> bytes = read_file_bytes(std::filesystem::path(from_utf8(path)));
	if (!bytes)
		return fail("the file can't be read");
	std::string error;
	std::optional<stream> audio = stream::open(std::move(*bytes), *settings, error);
	if (!audio)
		return fail(error);

	auto* s = new open_song{std::move(*audio)};
	media->duration = s->audio.duration();
	media->sample_rate = int(s->audio.sample_rate());
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	media->audio_track_count = 1;

	// What the media information window shows
	for (const auto& [name, value] : s->audio.file_info())
		host->info(tegu::msg::file_group, name, value);
	for (const auto& [name, value] : s->audio.tags())
		host->info(tegu::msg::tag_group, name, value);
	for (const auto& [name, value] : s->audio.info())
		host->info(tegu::msg::audio_group, name, value);
	return s;
}

void close(void* file) {
	delete static_cast<open_song*>(file);
}

int read_audio(void* file, tegu_audio_block* block) {
	auto& s = *static_cast<open_song*>(file);
	double start = 0;
	size_t frames = s.audio.read(s.samples.data(), block_frames, start);
	if (frames == 0)
		return TEGU_RESULT_END;
	block->samples = s.samples.data();
	block->frames = uint32_t(frames);
	block->time = start;
	return TEGU_RESULT_OK;
}

int read_video(void*, tegu_video_frame*) {
	return TEGU_RESULT_END;
}

int seek(void* file, double seconds) {
	static_cast<open_song*>(file)->audio.seek(seconds);
	return TEGU_RESULT_OK;
}

int set_repeat(void* file, int repeat) {
	static_cast<open_song*>(file)->audio.set_repeat(repeat != 0);
	return TEGU_RESULT_OK;
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, nullptr, set_repeat, nullptr};
	return &plugin;
}

}

}

TEGU_DEFINE_PLUGIN("VGM", "1.0")
TEGU_PLAYS_FILES("vgm|vgz|s98|dro|gym", 10, tegu::vgm::get_plugin,
	TEGU_PATTERN(0, "Vgm "), TEGU_PATTERN(0, "S98"), TEGU_PATTERN(0, "DBRAWOPL"), TEGU_PATTERN(0, "GYMX"))

TEGU_DEFINE_SETTINGS(tegu::vgm::options,
	TEGU_CHOICE(rate, "Sample rate", "48 kHz|44.1 kHz|96 kHz|32 kHz|22.05 kHz", 0))
