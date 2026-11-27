// The MIDI plugin, which plays MIDI files as the Microsoft GS Wavetable Synth of Windows plays them

#include "midi/sound_set.hpp"
#include "midi/stream.hpp"

#include "util/file_bytes.hpp"
#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace tegu::midi {

namespace {

constexpr size_t block_frames = 1024;

struct open_song {
	const tegu::host* host;
	std::shared_ptr<const song> data;
	const options* settings; // the host's, which change while the song plays
	std::string sound_set_path; // the UTF-8 path of the song's sound set, or empty for the one of Windows
	std::shared_ptr<const CDLSCollection> sound_set;
	stream audio;
	uint64_t position = 0; // the frame of the song the next block starts at
	bool repeat = false;
	std::vector<float> samples = std::vector<float>(block_frames * 2);
};

std::string setting_text(const char* text) {
	return text ? text : "";
}

// The sound set the settings choose, ready for the synth with their compatibility
std::shared_ptr<const CDLSCollection> load_chosen_sound_set(const options& settings, std::string& error) {
	std::string path = setting_text(settings.sound_set);
	return load_sound_set(path.empty() ? windows_sound_set() : std::filesystem::path(from_utf8(path)), synth_compatibility(settings), error);
}

std::string format_seconds(uint64_t time, const song& data) {
	return std::format("{:.3f} s", double(data.frame(time, 1000)) / 1000);
}

// What the media information window shows, which the song reports as it opens
void describe(const open_song& s) {
	const tegu::host& host = *s.host;
	const song& data = *s.data;
	auto add_text = [&](tegu::msg::info_group group, const char* name, const std::string& value) {
		if (!value.empty())
			host.info(group, name, to_utf8(from_code_page(value, CP_ACP)));
	};

	host.info(tegu::msg::file_group, "Format", std::format("{}MIDI file, format {}", data.riff ? "RIFF " : "", data.format));
	host.info(tegu::msg::file_group, "Tracks", std::to_string(data.track_count));
	if (data.division & 0x8000) {
		int fps = -int8_t(data.division >> 8);
		host.info(tegu::msg::file_group, "Time division", std::format("{} ticks a frame at {} frames a second", data.division & 0xFF, fps));
	} else {
		host.info(tegu::msg::file_group, "Time division", std::format("{} ticks a quarter note", data.division));
	}
	if (data.loop_start != 0 || data.loop_end != data.end)
		host.info(tegu::msg::file_group, "Loop", std::format("From {} to {}", format_seconds(data.loop_start, data), format_seconds(data.loop_end, data)));
	host.info(tegu::msg::file_group, "Sound set", s.sound_set_path.empty() ? to_utf8(windows_sound_set().wstring()) : s.sound_set_path);

	add_text(tegu::msg::tag_group, "Title", data.title);
	add_text(tegu::msg::tag_group, "Copyright", data.copyright);
}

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
	std::optional<song> data = read_song(*bytes, error);
	if (!data)
		return fail(error);
	if (data->end == 0)
		return fail("the song is empty");

	std::shared_ptr<const CDLSCollection> sound_set = load_chosen_sound_set(*settings, error);
	if (!sound_set)
		return fail(error);
	auto shared_data = std::make_shared<const song>(std::move(*data));
	auto* s = new open_song{host, shared_data, settings, setting_text(settings->sound_set), sound_set, stream(shared_data, sound_set, *settings)};
	media->duration = double(s->audio.length()) / sample_rate;
	media->sample_rate = sample_rate;
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	media->audio_track_count = 1;
	describe(*s);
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
	block->time = double(start) / sample_rate;
	return TEGU_RESULT_OK;
}

int read_video(void*, tegu_video_frame*) {
	return TEGU_RESULT_END;
}

int seek(void* file, double seconds) {
	auto& s = *static_cast<open_song*>(file);
	s.position = std::min(uint64_t(std::max(seconds, 0.0) * sample_rate), s.audio.length());
	s.audio.seek(s.position);
	return TEGU_RESULT_OK;
}

int set_repeat(void* file, int repeat) {
	auto& s = *static_cast<open_song*>(file);
	s.repeat = repeat != 0;
	s.audio.set_repeat(s.repeat);
	return TEGU_RESULT_OK;
}

// The song goes on from where it is with the new settings, as a seek there would play it. The sound
// set loads again, since whether it plays depends on the compatibility settings too. One that can't
// be read or played leaves the song as it plays. The player hears of the song's length, which the
// settings can change.
void settings_changed(void* file) {
	auto& s = *static_cast<open_song*>(file);
	std::string error;
	std::shared_ptr<const CDLSCollection> sound_set = load_chosen_sound_set(*s.settings, error);
	if (!sound_set)
		return;
	s.sound_set = std::move(sound_set);
	s.sound_set_path = setting_text(s.settings->sound_set);
	s.audio = stream(s.data, s.sound_set, *s.settings);
	s.audio.set_repeat(s.repeat);
	s.audio.seek(s.position);
	s.host->duration(double(s.audio.length()) / sample_rate);
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, nullptr, set_repeat, settings_changed};
	return &plugin;
}

}

}

TEGU_DEFINE_PLUGIN("MIDI", "1.0")
TEGU_PLAYS_FILES("mid|midi|rmi|kar", 10, tegu::midi::get_plugin, TEGU_PATTERN(0, "MThd"), TEGU_PATTERN(8, "RMID"))

TEGU_DEFINE_SETTINGS(tegu::midi::options,
	TEGU_FILE(sound_set, "Soundbank", "DLS soundbanks|*.dls"),
	TEGU_GROUP("Timing"),
	TEGU_TOGGLE(exact_timing, "Enable exact timing", false),
	TEGU_GROUP("Compatibility"),
	TEGU_TOGGLE(default_articulation, "Enable fallback articulations", false),
	TEGU_TOGGLE(any_drum_kit, "Enable fallback drum kits from other banks", false))
