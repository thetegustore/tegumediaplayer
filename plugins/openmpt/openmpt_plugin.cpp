// The OpenMPT plugin, which plays tracker modules, such as .mod, .xm, .it and .s3m files, with
// libopenmpt

#include "openmpt/stream.hpp"

#include "util/file_bytes.hpp"
#include "util/time_text.hpp"
#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace tegu::openmpt {

namespace {

constexpr size_t block_frames = 1024;

struct open_song {
	const options* settings; // the host's, which change while the song plays
	stream audio;
	double position = 0; // the second of the song the next block starts at
	bool repeat = false;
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
	std::optional<stream> audio = stream::open(*bytes, host->sub_track(), *settings, error);
	if (!audio)
		return fail(error);

	auto* s = new open_song{settings, std::move(*audio)};
	media->duration = s->audio.duration();
	media->sample_rate = int(s->audio.sample_rate());
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	media->audio_track_count = 1;
	media->sub_track_count = int(s->audio.sub_songs().size());

	// What the media information window shows
	for (const auto& [name, value] : s->audio.file_info())
		host->info(tegu::msg::file_group, name, value);
	for (const auto& [name, value] : s->audio.tags())
		host->info(tegu::msg::tag_group, name, value);
	for (const auto& [name, value] : s->audio.info())
		host->info(tegu::msg::audio_group, name, value);
	for (size_t i = 0; i < s->audio.sub_songs().size(); i++) {
		const sub_song& song = s->audio.sub_songs()[i];
		host->describe_sub_track(int(i), song.name, to_utf8(format_time(song.seconds, false)));
	}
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
	s.position = start + double(frames) / s.audio.sample_rate();
	block->samples = s.samples.data();
	block->frames = uint32_t(frames);
	block->time = start;
	return TEGU_RESULT_OK;
}

int read_video(void*, tegu_video_frame*) {
	return TEGU_RESULT_END;
}

int seek(void* file, double seconds) {
	auto& s = *static_cast<open_song*>(file);
	s.audio.seek(seconds);
	s.position = std::clamp(seconds, 0.0, s.audio.duration());
	return TEGU_RESULT_OK;
}

int set_repeat(void* file, int repeat) {
	auto& s = *static_cast<open_song*>(file);
	s.repeat = repeat != 0;
	s.audio.set_repeat(s.repeat);
	return TEGU_RESULT_OK;
}

// The song goes on with the new settings from where it is. A new rate comes with the next file.
void settings_changed(void* file) {
	auto& s = *static_cast<open_song*>(file);
	s.audio.apply(*s.settings);
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, nullptr, set_repeat, settings_changed};
	return &plugin;
}

}

}

TEGU_DEFINE_PLUGIN("OpenMPT", "1.0")
TEGU_PLAYS_FILES(
	"mptm|mod|s3m|xm|it|667|669|amf|ams|c67|cba|dbm|digi|dmf|dsm|dsym|dtm|etx|far|fc|fc13|fc14|fmt|fst|ftm|imf|ims|ice|j2b|m15|mdl|med|mms|mt2|mtm|mus|nst|okt|plm|psm|pt36|ptm|puma|rtm|sfx|sfx2|smod|st26|stk|stm|stx|stp|symmod|tcb|gmc|gtk|gt2|ult|unic|wow|xmf|gdm|mo3|oxm|umx|xpk|ppm|mmcmp",
	10, tegu::openmpt::get_plugin,
	TEGU_PATTERN(0, "IMPM"), TEGU_PATTERN(0, "Extended Module: "), TEGU_PATTERN(44, "SCRM"), TEGU_PATTERN(44, "PTMF"),
	TEGU_PATTERN(0, "MTM"), TEGU_PATTERN(0, "OKTASONG"), TEGU_PATTERN(0, "DBM0"), TEGU_PATTERN(0, "MMD0"), TEGU_PATTERN(0, "MMD1"),
	TEGU_PATTERN(1080, "M.K."), TEGU_PATTERN(1080, "M!K!"), TEGU_PATTERN(1080, "FLT4"), TEGU_PATTERN(1080, "FLT8"),
	TEGU_PATTERN(1080, "6CHN"), TEGU_PATTERN(1080, "8CHN"))

TEGU_DEFINE_SETTINGS(tegu::openmpt::options,
	TEGU_CHOICE(rate, "Sample rate", "48 kHz|44.1 kHz|96 kHz|32 kHz|22.05 kHz", 0),
	TEGU_CHOICE(interpolation, "Interpolation", "Default|None|Linear|Cubic|Sinc", 0),
	TEGU_NUMBER(stereo_separation, "Stereo separation", 0, 200, 5, 100),
	TEGU_TOGGLE(volume_ramping, "Enable volume ramping", true),
	TEGU_TOGGLE(amiga_resampler, "Enable Paula emulation", true))
