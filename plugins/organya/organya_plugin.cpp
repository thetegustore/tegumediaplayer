// The Organya plugin, which plays the .org songs of Cave Story and the other games and editors that
// use Organya, as DirectSound on Windows Vista and later plays them

#include "organya/stream.hpp"

#include "util/file_bytes.hpp"
#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace tegu::organya {

namespace {

constexpr size_t block_frames = 1024;

// OrgMaker 3's text about a song is in the Japanese code page of Windows
constexpr unsigned song_text_code_page = 932;

struct open_song {
	std::shared_ptr<const song> data;
	const options* settings; // the host's, which change while the song plays
	std::string soundbank;   // the UTF-8 path of the song's soundbank, or empty for the built-in one
	stream audio;
	uint64_t position = 0; // the frame of the song the next block starts at
	bool repeat = false;
	std::vector<float> samples = std::vector<float>(block_frames * 2);
};

// The song streamed with the settings, or nothing after setting the reason when their soundbank
// can't be read
std::optional<stream> make_stream(const std::shared_ptr<const song>& data, const options& settings, std::string& error) {
	std::string bank_path = settings.soundbank ? settings.soundbank : "";
	std::optional<soundbank> loaded_bank;
	if (!bank_path.empty()) {
		loaded_bank = load_soundbank(std::filesystem::path(from_utf8(bank_path)));
		if (!loaded_bank) {
			error = std::format("the soundbank {} can't be read", bank_path);
			return std::nullopt;
		}
	}
	return stream(data, loaded_bank ? *loaded_bank : builtin_soundbank(), settings);
}

// What the media information window shows, which the song reports as it opens
void describe(const tegu::host& host, const song& data, const std::string& soundbank) {
	auto add_text = [&](tegu::msg::info_group group, const char* name, const std::string& value) {
		if (!value.empty())
			host.info(group, name, to_utf8(from_code_page(value, song_text_code_page)));
	};

	host.info(tegu::msg::file_group, "Format", std::format("Organya, version {}", data.version));
	host.info(tegu::msg::file_group, "Step length", std::format("{} ms", data.step_ms));
	host.info(tegu::msg::file_group, "Repeat", std::format("From step {} to step {}", data.repeat_start, data.repeat_end));
	host.info(tegu::msg::file_group, "Soundbank", soundbank.empty() ? "Default" : soundbank);

	add_text(tegu::msg::tag_group, "Title", data.title);
	add_text(tegu::msg::tag_group, "Artist", data.author);
	add_text(tegu::msg::tag_group, "Version", data.song_version);
	add_text(tegu::msg::tag_group, "Comments", data.comment);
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
	std::optional<song> data = read_song(*bytes);
	if (!data)
		return fail("the file isn't an Organya song, or it is cut short");
	if (!player::playable(*data))
		return fail("the song ends before its first step");

	auto shared_data = std::make_shared<const song>(std::move(*data));
	std::string error;
	std::optional<stream> audio = make_stream(shared_data, *settings, error);
	if (!audio)
		return fail(error);
	auto* s = new open_song{shared_data, settings, settings->soundbank ? settings->soundbank : "", std::move(*audio)};
	media->duration = double(s->audio.length()) / dsound::output_rate;
	media->sample_rate = dsound::output_rate;
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	media->audio_track_count = 1;
	describe(*host, *s->data, s->soundbank);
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
	block->time = double(start) / dsound::output_rate;
	return TEGU_RESULT_OK;
}

int read_video(void*, tegu_video_frame*) {
	return TEGU_RESULT_END;
}

int seek(void* file, double seconds) {
	auto& s = *static_cast<open_song*>(file);
	s.position = std::min(uint64_t(std::max(seconds, 0.0) * dsound::output_rate), s.audio.length());
	s.audio.seek(s.position);
	return TEGU_RESULT_OK;
}

int set_repeat(void* file, int repeat) {
	auto& s = *static_cast<open_song*>(file);
	s.repeat = repeat != 0;
	s.audio.set_repeat(s.repeat);
	return TEGU_RESULT_OK;
}

// The song goes on from where it is with the new settings, as a seek there would play it. A
// soundbank that can't be read leaves the song as it plays.
void settings_changed(void* file) {
	auto& s = *static_cast<open_song*>(file);
	std::string error;
	std::optional<stream> audio = make_stream(s.data, *s.settings, error);
	if (!audio)
		return;
	s.audio = std::move(*audio);
	s.soundbank = s.settings->soundbank ? s.settings->soundbank : "";
	s.audio.set_repeat(s.repeat);
	s.audio.seek(s.position);
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, nullptr, set_repeat, settings_changed};
	return &plugin;
}

}

}

TEGU_DEFINE_PLUGIN("Organya", "1.0")
TEGU_PLAYS_FILES("org", 10, tegu::organya::get_plugin, TEGU_PATTERN(0, "Org-0"))

TEGU_DEFINE_SETTINGS(tegu::organya::options,
	TEGU_FILE(soundbank, "Soundbank", "Organya soundbanks|*.wdb"),
	TEGU_HELP(TEGU_TOGGLE(high_precision, "Enable exact timing", false),
		"If disabled, timing is quantized to DirectSound's 10ms buffer size."),
	TEGU_CHOICE(interpolation, "Interpolation", "Lagrange|Sinc|Linear|Nearest", 0),
	TEGU_GROUP("Compatibility"),
	TEGU_HELP(TEGU_CHOICE(volume_levels, "Volume levels", "Cave Story|OrgMaker", 0),
		"Cave Story has a lower volume ceiling than OrgMaker, but they share the same volume floor."),
	TEGU_HELP(TEGU_CHOICE(tuning, "Tuning", "Default|OrgMaker 2.x", tegu::organya::tuning_default),
		"OrgMaker 2.x uses more precise tuning than standard Organya, which can affect phasing."),
	TEGU_HELP(TEGU_CHOICE(note_changes, "Note changes", "Default|OrgMaker 1.0", tegu::organya::note_changes_default),
		"In OrgMaker 1.0 and 1.1, when playing a note immediately following a note on the same octave, it will reuse the note's state if on a different key, which can affect phasing."),
	TEGU_HELP(TEGU_TOGGLE(volume_bug_1_0, "Enable OrgMaker 1.0 volume bug", false),
		"In OrgMaker 1.0 and 1.1, a volume change on a track which isn't playing any notes will apply it to the wrong track."),
	TEGU_HELP(TEGU_TOGGLE(cs_pizzicato_bug, "Enable Cave Story broken pizzicato", false),
		"In Cave Story, pizzicato notes still loop, which only results in normal notes with slightly longer tails."),
	TEGU_HELP(TEGU_TOGGLE(cs_volume_bug, "Enable Cave Story volume bug", false),
		"In Cave Story, the last volume change on a track does not apply."),
	TEGU_HELP(TEGU_TOGGLE(cs_percussion, "Enable Cave Story drum set", false),
		"In Cave Story, the drum set is fixed for each track."),
	TEGU_HELP(TEGU_TOGGLE(no_volume_ramp, "Disable volume ramping", false),
		"Volume and pan changes jump instead of sliding over 4 ms, which clicks."),
	TEGU_HELP(TEGU_TOGGLE(no_loop_bug, "Disable DirectSound loop bug", false),
		"In DirectSound, a note that ends in the same 10 ms as it starts can keep looping."))
