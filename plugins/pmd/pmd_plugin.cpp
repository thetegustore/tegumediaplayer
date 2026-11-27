// The PMD plugin, which plays the songs of Professional Music Driver, the sound driver of many PC-98
// games, on an emulated YM2608

#include "pmd/stream.hpp"

#include "util/file_bytes.hpp"
#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <windows.h>

#include <algorithm>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace tegu::pmd {

namespace {

constexpr size_t block_frames = 1024;

struct open_song {
	const tegu::host* host;
	std::vector<uint8_t> bytes;
	std::filesystem::path folder;
	const options* settings; // the host's, which change while the song plays
	stream audio;
	uint64_t position = 0; // the frame of the song the next block starts at
	bool repeat = false;
	std::vector<float> samples = std::vector<float>(block_frames * 2);
};

// The pmd-samples folder next to the plugin
std::filesystem::path default_samples() {
	wchar_t module[MAX_PATH] = {};
	DWORD size = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), module, MAX_PATH);
	if (size == 0 || size >= MAX_PATH)
		return {};
	return std::filesystem::path(module).parent_path() / L"pmd-samples";
}

void* open(const tegu::host* host, const char* path, tegu_media* media) {
	auto fail = [&](const std::string& message) -> void* {
		host->error(message);
		return nullptr;
	};
	const auto* settings = static_cast<const options*>(host->settings());

	std::filesystem::path file = std::filesystem::absolute(from_utf8(path));
	std::optional<std::vector<uint8_t>> bytes = read_file_bytes(file);
	if (!bytes)
		return fail("the file can't be read");
	std::string error;
	std::optional<stream> audio = stream::open(*bytes, file.parent_path(), default_samples(), *settings, error);
	if (!audio)
		return fail(error);

	auto* s = new open_song{host, std::move(*bytes), file.parent_path(), settings, std::move(*audio)};
	media->duration = double(s->audio.length()) / s->audio.sample_rate();
	media->sample_rate = s->audio.sample_rate();
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	media->audio_track_count = 1;

	// What the media information window shows
	host->info(tegu::msg::file_group, "Format", "Professional Music Driver");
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
	uint64_t start = 0;
	size_t frames = s.audio.read(s.samples.data(), block_frames, start);
	if (frames == 0)
		return TEGU_RESULT_END;
	s.position = start + frames;
	block->samples = s.samples.data();
	block->frames = uint32_t(frames);
	block->time = double(start) / s.audio.sample_rate();
	return TEGU_RESULT_OK;
}

int read_video(void*, tegu_video_frame*) {
	return TEGU_RESULT_END;
}

int seek(void* file, double seconds) {
	auto& s = *static_cast<open_song*>(file);
	s.position = std::min(uint64_t(std::max(seconds, 0.0) * s.audio.sample_rate()), s.audio.length());
	s.audio.seek(s.position);
	return TEGU_RESULT_OK;
}

int set_repeat(void* file, int repeat) {
	auto& s = *static_cast<open_song*>(file);
	s.repeat = repeat != 0;
	s.audio.set_repeat(s.repeat);
	return TEGU_RESULT_OK;
}

// The song goes on from the same time with the new settings, as a seek there would play it. Settings
// it can't play with leave the song as it plays. The player hears of the song's length, which the
// settings can change.
void settings_changed(void* file) {
	auto& s = *static_cast<open_song*>(file);
	std::string error;
	double seconds = double(s.position) / s.audio.sample_rate();
	std::optional<stream> audio = stream::open(s.bytes, s.folder, default_samples(), *s.settings, error);
	if (!audio)
		return;
	s.audio = std::move(*audio);
	s.audio.set_repeat(s.repeat);
	s.position = std::min(uint64_t(seconds * s.audio.sample_rate()), s.audio.length());
	s.audio.seek(s.position);
	s.host->duration(double(s.audio.length()) / s.audio.sample_rate());
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, nullptr, set_repeat, settings_changed};
	return &plugin;
}

}

}

TEGU_DEFINE_PLUGIN("Professional Music Driver (PMD)", "1.0")
TEGU_PLAYS_FILES("m|m2|mz", 10, tegu::pmd::get_plugin)

TEGU_DEFINE_SETTINGS(tegu::pmd::options,
	TEGU_FOLDER(samples, "Soundbank folder"),
	TEGU_CHOICE(rate, "Sample rate", "55.5 kHz|48 kHz|44.1 kHz|22.05 kHz|11.025 kHz", 0),
	TEGU_GROUP("Drums"),
	TEGU_TOGGLE(rhythm_with_ssg_drums, "Rhythm sounds with SSG drums", true),
	TEGU_TOGGLE(pps_drums, "PPS drums", false))
