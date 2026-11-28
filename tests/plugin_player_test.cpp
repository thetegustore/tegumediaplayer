// Playing files through a plugin in its own process: what plays and how it is described, the
// plugin's settings, and how the player reports a plugin that refuses, crashes or hangs. The plugin process is this program, run
// with plugin_host_argument. Audio goes to memory and the window stays hidden.
//
//   plugin_player_test <folder holding tegu_test_plugin.dll>

#include "audio/capture_output.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "support/check.hpp"
#include "support/child_processes.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/played_audio.hpp"
#include "support/temporary_folder.hpp"
#include "support/wait.hpp"
#include "ui_strings.hpp"
#include "util/png_file.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <memory>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;

// A player with the test plugin in a hidden window, whose audio goes to memory in the format, and a
// folder for the files it plays.
//
// What the player does takes as long as the machine needs, such as while other tests run, so the
// tests wait for it without a time limit of their own and measure playing in the audio played.
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	capture_output* audio = nullptr; // the player's
	std::unique_ptr<player> p;

	explicit fixture(audio_output::format output = {48000, 2, 3}) {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		auto capture = std::make_unique<capture_output>(output);
		audio = capture.get();
		p = std::make_unique<player>(window, window, std::move(capture));
		set_timeouts({});
	}

	void set_timeouts(const plugin_timeouts& timeouts) {
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		p->set_plugins(find_plugins(plugin_folder), executable, timeouts);
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	// A file the test plugin plays in the mode
	std::wstring file(const wchar_t* name, const char* mode) {
		std::filesystem::path path = folder.path / name;
		test::write_text(path, std::string("TEGUTEST ") + mode);
		return path.wstring();
	}

	// Opens a file with the test plugin
	void open(const wchar_t* name, const char* mode) { p->open(file(name, mode), 0, "tegu_test_plugin"); }

	bool title_has(std::wstring_view text) const { return p->title().find(text) != std::wstring::npos; }

	// Whether the title is the error text for the file with any reason, wherever the text puts the
	// reason
	bool title_is_error(string_id id, const std::wstring& name) const {
		std::wstring pattern = format_ui_string(id, name, std::wstring(1, L'\x1'));
		size_t reason = pattern.find(L'\x1');
		std::wstring title = p->title();
		return reason != std::wstring::npos && title.size() > pattern.size() - 1 && title.starts_with(std::wstring_view(pattern).substr(0, reason)) && title.ends_with(std::wstring_view(pattern).substr(reason + 1));
	}
};

uint32_t middle_pixel(const pixel_image& image) {
	CHECK(!image.empty());
	return image.empty() ? 0 : image.pixels[size_t(image.height / 2) * size_t(image.width) + size_t(image.width / 2)];
}

// The pixel in the middle of the frame shown at the time of the open file, after a seek there
uint32_t middle_pixel_after_seek(fixture& f, double time) {
	f.p->set_paused(true);
	f.p->seek(time, seek_mode::exact);
	CHECK(test::wait_until([&] { return std::fabs(f.p->frame_time() - time) < 0.001; }));
	std::wstring path = (f.folder.path / L"frame.png").wstring();
	CHECK(f.p->save_frame(path));
	return middle_pixel(read_png(path.c_str()));
}

// The pixel in the middle of the frame shown at the time, with a new file paused there
uint32_t middle_pixel_at(fixture& f, const char* mode, double time) {
	f.open(L"frames.tegutest", mode);
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	return middle_pixel_after_seek(f, time);
}

int green(uint32_t pixel) {
	return int((pixel >> 8) & 0xff);
}

int red(uint32_t pixel) {
	return int((pixel >> 16) & 0xff);
}

// Whether each 8-bit channel of the two pixels differs by no more than the tolerance
bool pixels_match(uint32_t a, uint32_t b, int tolerance) {
	for (int shift = 0; shift < 32; shift += 8) {
		if (std::abs(int((a >> shift) & 0xff) - int((b >> shift) & 0xff)) > tolerance)
			return false;
	}
	return true;
}

std::wstring field(const std::vector<info_field>& fields, std::wstring_view name) {
	auto it = std::find_if(fields.begin(), fields.end(), [&](const info_field& f) { return f.name == name; });
	return it == fields.end() ? std::wstring() : it->value;
}

// The playing plugin's process keeps running, and an idle one stops until its next file
void an_idle_plugin_process_stops() {
	fixture f;
	plugin_timeouts idle_soon;
	idle_soon.idle_ms = 300;
	f.set_timeouts(idle_soon);

	// The playing process outlives its idle time
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	ULONGLONG idle_passed = GetTickCount64() + 1000;
	while (GetTickCount64() < idle_passed) {
		f.p->stop_idle_plugins();
		Sleep(10);
	}
	CHECK(test::running_child_processes() == 1);

	f.p->close();
	CHECK(test::wait_until([&] {
		f.p->stop_idle_plugins();
		return test::running_child_processes() == 0;
	}));

	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
}

void plays_a_file_through_its_plugin() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(f.p->handler() == "tegu_test_plugin");
	CHECK(test::wait_until([&] { return f.p->ended(); }));

	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, ui_string(str::media_info::plugin)) == L"Tegu test plugin");
	CHECK(info && field(info->tags, L"Title") == L"tone");
	CHECK(info && info->streams.size() == 2);
	CHECK(f.p->duration() == 2.0);
	playback_statistics st = f.p->statistics();
	CHECK(st.audio_decoded > 0);
	CHECK(st.video_shown > 0);
	CHECK(st.video_format == "bgra");
}

// A plugin that stops decoding for less time than the audio queue holds plays on without a gap, even
// with blocks too short to fill the queue by themselves
void a_short_stall_plays_without_a_gap() {
	fixture f;
	f.open(L"stall.tegutest", "stall");
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	CHECK(f.p->statistics().audio_gaps == 0);
}

// Without a stream buffer, the queue holds only what the device asks for, and the stall is heard
void a_stall_longer_than_the_stream_buffer_is_heard() {
	fixture f;
	f.p->set_stream_buffer(0);
	f.open(L"stall.tegutest", "stall");
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	CHECK(f.p->statistics().audio_gaps > 0);
}

void repeat_plays_the_plugins_own_loop() {
	fixture f;
	f.p->set_repeat(true);
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));

	// After the end at 2 s, the plugin goes on at 0.48 s by itself, so the file never ends and the
	// position falls back into the loop
	CHECK(test::play_for(*f.audio, 2.7));
	CHECK(!f.p->ended());
	double position = f.p->position();
	CHECK(position > 0.6 && position < 1.6);
	CHECK(f.p->statistics().audio_gaps == 0);
}

// Shortly before the end of the file, the plugin has rendered audio ahead of what plays, from the
// loop after it, which must not play
void turning_repeat_off_ends_the_pass_that_plays() {
	fixture f;
	f.p->set_repeat(true);
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] {
		double position = f.p->position();
		return position >= 1.7 && position < 1.9;
	}));
	f.audio->start_recording();
	f.p->set_repeat(false);
	double position = f.p->position();

	// The file ends at 2 s, and what plays until then is the rest of the tone
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	std::vector<float> heard = f.audio->stop_recording();
	auto last_sound = std::find_if(heard.rbegin(), heard.rend(), [](float s) { return std::fabs(s) > 1e-4f; });
	double played = double(heard.rend() - last_sound) / 2 / 48000;
	CHECK(played < 2.0 - position + 0.5);
}

void a_file_for_a_plugin_the_player_lacks_fails_to_open() {
	fixture f;
	f.p->open(f.file(L"tone.tegutest", "tone"), 0, "missing_plugin", 2);
	CHECK(f.p->handler().empty());
	CHECK(f.p->sub_track() == 0);
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::player::cant_open, std::wstring(L"tone.tegutest"), ui_string(str::player::no_plugin))); }));
	CHECK(!f.title_has(L"FFmpeg"));
}

// The window opens a file that no turned-on plugin claims with no handler, and the player says why.
// The plugins that claim files still play them.
void a_file_no_plugin_claims_fails_to_open() {
	fixture f;
	f.p->open(f.file(L"film.mkv", "tone"), 0, "");
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::player::cant_open, std::wstring(L"film.mkv"), ui_string(str::player::no_plugin))); }));
	CHECK(!f.title_has(L"FFmpeg"));
	CHECK(!f.p->has_media());

	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	CHECK(f.p->handler() == "tegu_test_plugin");
}

// A field of the audio stream's in the media information, or empty
std::wstring audio_field(const std::shared_ptr<const media_info>& info, std::wstring_view name) {
	if (!info)
		return {};
	for (const stream_info& stream : info->streams) {
		if (stream.kind == ui_string(str::media_info::audio_kind))
			return field(stream.fields, name);
	}
	return {};
}

// Zero crossings of one channel of the interleaved samples, from the first that sounds, as a tone's
// frequency at 48 kHz
double frequency(const std::vector<float>& samples, size_t channels, size_t channel) {
	int crossings = 0;
	size_t frames = samples.size() / channels;
	size_t first = 0;
	while (first < frames && samples[first * channels + channel] == 0)
		first++;
	for (size_t i = first + 1; i < frames; i++) {
		if ((samples[(i - 1) * channels + channel] < 0) != (samples[i * channels + channel] < 0))
			crossings++;
	}
	return double(crossings) / 2 / (double(frames - std::min(first, frames)) / 48000);
}

// The plugin gives 5.1 in the order BR FC LFE FL BL FR, with channel i at 200 + 100 * i Hz, and each
// plays on its own speaker of a 5.1 device, whose channels go FL FR FC LFE BL BR
void a_layout_of_the_plugins_own_order_plays_each_channel_on_its_speaker() {
	fixture f({48000, 6, 0x3f});
	f.audio->start_recording();
	f.open(L"surround.tegutest", "speakers_51");
	CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 20; }));
	CHECK(test::play_for(*f.audio, 0.5));
	std::vector<float> heard = f.audio->stop_recording();
	const double expected[6] = {500, 700, 300, 400, 600, 200};
	for (size_t c = 0; c < 6; c++) {
		double hz = frequency(heard, 6, c);
		CHECK(std::fabs(hz - expected[c]) < 30);
		if (std::fabs(hz - expected[c]) >= 30)
			std::fprintf(stderr, "  channel %zu plays %g Hz, not %g Hz\n", c, hz, expected[c]);
	}
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(audio_field(info, ui_string(str::media_info::speakers)) == L"5.1");
}

// RMS of one channel in interleaved samples
double channel_rms(const std::vector<float>& samples, size_t channels, size_t channel) {
	size_t frames = samples.size() / channels;
	if (frames == 0)
		return 0;
	double sum = 0;
	for (size_t i = 0; i < frames; i++) {
		double v = samples[i * channels + channel];
		sum += v * v;
	}
	return std::sqrt(sum / double(frames));
}

// A device whose mask reports hexagonal (FL FR FC BL BR BC = 0x137) plays the chosen 5.1 layout
// instead, putting LFE/BL/BR on channels 3/4/5
void speaker_layout_override_plays_the_chosen_layout() {
	fixture f({48000, 6, 0x137});
	audio_conversion conv;
	conv.speaker_layout = "5.1";
	f.p->set_conversion(conv);
	f.audio->start_recording();
	f.open(L"surround.tegutest", "speakers_51");
	CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 20; }));
	CHECK(test::play_for(*f.audio, 0.5));
	std::vector<float> heard = f.audio->stop_recording();
	const double expected[6] = {500, 700, 300, 400, 600, 200};
	for (size_t c = 0; c < 6; c++) {
		double hz = frequency(heard, 6, c);
		CHECK(std::fabs(hz - expected[c]) < 30);
	}
}

// Speaker settings take effect live while a file plays: upmix, balance, mono, prevent clipping,
// subwoofer crossover and speaker layout
void speaker_settings_apply_while_playing() {
	fixture f({48000, 6, 0x3f});
	f.p->set_repeat(true);
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 15; }));

	auto capture = [&](const audio_conversion& conv) {
		f.p->set_conversion(conv);
		CHECK(test::play_for(*f.audio, 0.12)); // let the active 20 ms buffer drain and pick up the new conversion
		return test::record(*f.audio, 0.2);
	};

	// Default: stereo plays on FL/FR only; FC/LFE/BL/BR stay silent
	audio_conversion conv;
	std::vector<float> heard = capture(conv);
	CHECK(channel_rms(heard, 6, 0) > 0.05 && channel_rms(heard, 6, 1) > 0.05);
	CHECK(channel_rms(heard, 6, 2) < 1e-5 && channel_rms(heard, 6, 3) < 1e-5 && channel_rms(heard, 6, 4) < 1e-5 && channel_rms(heard, 6, 5) < 1e-5);

	// Upmix Copy: FC, BL and BR all sound live
	conv.upmix = upmix_mode::copy;
	heard = capture(conv);
	CHECK(channel_rms(heard, 6, 2) > 0.05 && channel_rms(heard, 6, 4) > 0.05 && channel_rms(heard, 6, 5) > 0.05);

	// Balance -100: right speakers (FR, BR) go silent while left (FL, BL) and center (FC) stay loud
	conv.balance = -100;
	heard = capture(conv);
	CHECK(channel_rms(heard, 6, 0) > 0.05 && channel_rms(heard, 6, 2) > 0.05 && channel_rms(heard, 6, 4) > 0.05);
	CHECK(channel_rms(heard, 6, 1) < 1e-5 && channel_rms(heard, 6, 5) < 1e-5);

	// Mono + Balance 0 + Prevent clipping: every full-range speaker plays identically, lower than unclipped
	conv.balance = 0;
	conv.upmix = upmix_mode::off;
	conv.mono = true;
	conv.prevent_clipping = false;
	std::vector<float> mono_unclipped = capture(conv);
	double unclipped_fl = channel_rms(mono_unclipped, 6, 0);
	CHECK(unclipped_fl > 0.05 && std::fabs(channel_rms(mono_unclipped, 6, 2) - unclipped_fl) < 0.01);

	conv.prevent_clipping = true;
	std::vector<float> mono_clipped = capture(conv);
	CHECK(channel_rms(mono_clipped, 6, 0) < unclipped_fl * 0.8);

	// Subwoofer crossover at 200 Hz: the 440 Hz tone on both fronts keeps the LR4 high-pass gain
	// k / (1 + k) there, with k = (440 / 200)^4, and the LFE gets the low-pass gain 1 / (1 + k) of their
	// sum. Each level is the median over 50 ms blocks, so neither the blocks played before the change
	// nor the click where the tone jumps in phase at its loop point move it.
	conv.mono = false;
	conv.prevent_clipping = false;
	conv.subwoofer_crossover = 200;
	f.p->set_conversion(conv);
	heard = test::record(*f.audio, 0.5);
	auto median_rms = [&](size_t channel) {
		constexpr size_t block_frames = 2400;
		std::vector<double> levels;
		for (size_t at = 0; at + block_frames * 6 <= heard.size(); at += block_frames * 6)
			levels.push_back(channel_rms(std::vector<float>(heard.begin() + ptrdiff_t(at), heard.begin() + ptrdiff_t(at + block_frames * 6)), 6, channel));
		CHECK(levels.size() >= 5);
		std::ranges::sort(levels);
		return levels.empty() ? 0.0 : levels[levels.size() / 2];
	};
	double k = std::pow(440.0 / 200.0, 4);
	double tone_rms = 0.25 / std::sqrt(2.0);
	CHECK(std::fabs(median_rms(0) / (tone_rms * k / (1 + k)) - 1) < 0.01);
	CHECK(std::fabs(median_rms(3) / (2 * tone_rms / (1 + k)) - 1) < 0.01);

	// Speaker layout override to stereo: channels 2..5 go silent live
	conv.subwoofer_crossover = 0;
	conv.speaker_layout = "stereo";
	heard = capture(conv);
	CHECK(channel_rms(heard, 6, 0) > 0.05 && channel_rms(heard, 6, 1) > 0.05);
	CHECK(channel_rms(heard, 6, 2) < 1e-5 && channel_rms(heard, 6, 3) < 1e-5 && channel_rms(heard, 6, 4) < 1e-5 && channel_rms(heard, 6, 5) < 1e-5);
}

// Binaural layouts (BIL BIR) skip both headphone virtualization and crossfeed. Normal stereo skips
// virtualization and receives crossfeed.
void binaural_layout_skips_virtualization_and_crossfeed() {
	// Binaural with left-only 440 Hz tone: right ear must stay silent even with virtualization and
	// crossfeed enabled
	{
		fixture f({48000, 2, 3});
		f.p->set_repeat(true);
		f.open(L"binaural.tegutest", "binaural");
		CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 15; }));

		auto capture = [&](const audio_conversion& conv) {
			f.p->set_conversion(conv);
			CHECK(test::play_for(*f.audio, 0.12));
			return test::record(*f.audio, 0.2);
		};

		audio_conversion virt_on;
		virt_on.headphone_virtualization = true;
		std::vector<float> with_virt = capture(virt_on);
		CHECK(channel_rms(with_virt, 2, 0) > 0.05);
		CHECK(channel_rms(with_virt, 2, 1) < 1e-5);

		audio_conversion cf_on;
		cf_on.crossfeed = crossfeed_level::jmeier;
		std::vector<float> with_cf = capture(cf_on);
		CHECK(channel_rms(with_cf, 2, 0) > 0.05);
		CHECK(channel_rms(with_cf, 2, 1) < 1e-5);
	}

	// Regular stereo (FL FR) with a left-only 440 Hz tone isn't virtualized, which is for surround, so
	// the right ear stays silent. Crossfeed gives it energy, with virtualization on or off.
	{
		fixture f({48000, 2, 3});
		f.p->set_repeat(true);
		f.open(L"left_only.tegutest", "left_only");
		CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 15; }));

		auto capture = [&](const audio_conversion& conv) {
			f.p->set_conversion(conv);
			CHECK(test::play_for(*f.audio, 0.12));
			return test::record(*f.audio, 0.2);
		};

		audio_conversion virt_on;
		virt_on.headphone_virtualization = true;
		std::vector<float> with_virt = capture(virt_on);
		CHECK(channel_rms(with_virt, 2, 0) > 0.02);
		CHECK(channel_rms(with_virt, 2, 1) < 1e-5);

		audio_conversion cf_on;
		cf_on.crossfeed = crossfeed_level::jmeier;
		std::vector<float> with_cf = capture(cf_on);
		CHECK(channel_rms(with_cf, 2, 0) > 0.02);
		CHECK(channel_rms(with_cf, 2, 1) > 0.01);

		audio_conversion both = cf_on;
		both.headphone_virtualization = true;
		std::vector<float> with_both = capture(both);
		CHECK(channel_rms(with_both, 2, 1) > 0.01);
	}
}

// 5.1 plays through the HRTF set, which loads before the file plays, so nothing waits for it. Its
// ears differ from the plain mix down to stereo.
void surround_is_virtualized_without_a_gap() {
	fixture f({48000, 2, 3});
	audio_conversion virt_on;
	virt_on.headphone_virtualization = true;
	f.p->set_conversion(virt_on);
	f.p->set_repeat(true);

	// Until the set has loaded, the file plays silence. Once it is heard, the set is there, and the
	// file opens again with statistics of its own.
	f.open(L"surround.tegutest", "speakers_51");
	CHECK(test::wait_until([&] { return channel_rms(test::record(*f.audio, 0.05), 2, 0) > 0.02; }));
	f.open(L"surround.tegutest", "speakers_51");
	CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 15; }));
	CHECK(test::play_for(*f.audio, 0.12));
	std::vector<float> virtualized = test::record(*f.audio, 0.2);
	CHECK(f.p->statistics().audio_gaps == 0);
	CHECK(channel_rms(virtualized, 2, 0) > 0.02 && channel_rms(virtualized, 2, 1) > 0.02);

	f.p->set_conversion({});
	CHECK(test::play_for(*f.audio, 0.12));
	std::vector<float> plain = test::record(*f.audio, 0.2);
	double difference = 0;
	size_t count = std::min(plain.size(), virtualized.size());
	for (size_t i = 0; i < count; i++)
		difference += double(plain[i] - virtualized[i]) * double(plain[i] - virtualized[i]);
	CHECK(count > 0 && std::sqrt(difference / double(count)) > 0.01);
}

// An audio delay of 300 ms sets the position, which the audio clock gives, that far behind the audio
// that played, and the frame on screen follows it
void the_audio_delay_moves_the_clock_and_video_follows() {
	fixture f;
	f.open(L"delay.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media() && f.p->position() > 0.2; }));
	double before = f.p->position();
	int64_t start = f.audio->played_frames();
	f.p->set_audio_delay(0.3);
	CHECK(test::play_for(*f.audio, 0.6));
	double position = f.p->position();
	double expected = before + double(f.audio->played_frames() - start) / 48000 - 0.3;
	CHECK(std::fabs(position - expected) < 0.05);
	if (std::fabs(position - expected) >= 0.05)
		std::fprintf(stderr, "  position %g, expected %g\n", position, expected);

	// A frame decoded late shows late, and the frames after it catch up with the clock. Near the end
	// the last frame meets the clock anyway, so they have to meet well before.
	bool follows = false;
	CHECK(test::wait_until([&] {
		double now = f.p->position();
		follows = std::fabs(f.p->frame_time() - now) < 0.1 && now < 1.5;
		return follows || now >= 1.5;
	}));
	CHECK(follows);
}

// The file's ReplayGain tags set its level while it plays: -6.02 dB halves it, and a preamp that
// would pass the tagged peak of 0.25 stops at four times the level
void replay_gain_tags_set_the_level_while_playing() {
	fixture f;
	f.p->set_limiter(false);
	f.p->set_repeat(true);
	f.open(L"replay_gain.tegutest", "replay_gain");
	CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 15; }));

	auto level = [&](const replay_gain_options& options) {
		f.p->set_replay_gain(options);
		CHECK(test::play_for(*f.audio, 0.12));
		return channel_rms(test::record(*f.audio, 0.2), 2, 0);
	};
	double off = level({});
	CHECK(off > 0.05);
	replay_gain_options track;
	track.mode = replay_gain_mode::track;
	CHECK(std::fabs(level(track) / off - 0.5) < 0.005);
	track.preamp = 20;
	CHECK(std::fabs(level(track) / off - 4) < 0.04);
}

// The tone is on the channel of unknown position only, which no speaker plays, and the media
// information notes the channel
void a_channel_of_unknown_position_is_silent() {
	fixture f;
	f.audio->start_recording();
	f.open(L"unknown.tegutest", "unknown_speaker");
	CHECK(test::wait_until([&] { return f.p->statistics().audio_decoded > 20; }));
	CHECK(test::play_for(*f.audio, 0.3));
	std::vector<float> heard = f.audio->stop_recording();
	CHECK(!heard.empty() && std::ranges::all_of(heard, [](float s) { return s == 0; }));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(audio_field(info, ui_string(str::media_info::silent_channels)) == format_ui_string(str::media_info::no_speaker_position, std::wstring(L"3")));
}

void more_than_two_channels_without_speakers_fail_to_open() {
	fixture f;
	f.open(L"unnamed.tegutest", "unnamed_6ch");
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::plugin_host::audio_speakers, 6)); }));
	CHECK(!f.p->has_media());
}

void the_users_settings_reach_the_plugin() {
	fixture f;
	f.p->set_plugin_settings({{"tegu_test_plugin", {{"green", "200"}, {"loud", "0"}, {"shape", "2"}, {"label", "fancy"}, {"sample_file", "C:\\a.smp"}}}});
	uint32_t pixel = middle_pixel_at(f, "tone", 1.0);
	CHECK(std::abs(green(pixel) - 200) <= 2);
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, L"Settings") == L"quiet, shape 2, fancy, C:\\a.smp, ");
}

void a_plugin_without_values_has_its_defaults() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, L"Settings") == L"loud, shape 1, plain, , ");
}

void a_settings_change_reaches_the_open_file() {
	fixture f;
	uint32_t before = middle_pixel_at(f, "tone", 1.0);
	CHECK(std::abs(green(before) - 128) <= 2);
	CHECK(std::abs(red(before) - 64) <= 2);

	f.p->set_plugin_settings({{"tegu_test_plugin", {{"green", "50"}}}});
	uint32_t after = middle_pixel_after_seek(f, 1.2);
	CHECK(std::abs(green(after) - 50) <= 2);
	CHECK(std::abs(red(after) - 74) <= 2); // the plugin heard of one change
}

void opens_the_sub_track_asked_for() {
	fixture f;
	f.p->open(f.file(L"songs.tegutest", "songs"), 0, "tegu_test_plugin", 1);
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	CHECK(f.p->sub_track() == 1);
	CHECK(f.p->sub_track_count() == 3);
	std::wstring tagged = format_ui_string(str::media_info::artist_title, std::wstring(L"Another Artist"), std::wstring(L"songs"));
	std::wstring track = L" " + format_ui_string(str::audio_track::label, 1, 2); // the test plugin's files have two tracks
	CHECK(f.p->title() == format_ui_string(str::player::sub_track_title, tagged, std::wstring(L"Second song")) + track); // the sub-track's own artist
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, L"Sub-track") == L"1");
	std::vector<info_field> names = {{L"First song", L"0:02"}, {L"Second song", L"0:02"}, {format_ui_string(str::media_info::sub_track, 3), L""}};
	CHECK(info && info->sub_tracks == names);
	CHECK(info && field(info->tags, L"Artist") == L"Another Artist");
}

// A sub-track's own cover art replaces the file's, and the others keep the file's
void shows_a_sub_tracks_own_cover_art() {
	fixture f;
	f.p->open(f.file(L"songs.tegutest", "songs"), 0, "tegu_test_plugin", 1);
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && !info->cover.empty() && info->cover.pixels[0] == 0xff0000ff);

	f.p->open(f.file(L"songs.tegutest", "songs"), 0, "tegu_test_plugin", 0);
	CHECK(test::wait_until([&] { return f.p->has_media() && f.p->sub_track() == 0; }));
	info = f.p->info();
	CHECK(info && !info->cover.empty() && info->cover.pixels[0] == 0xffff0000);
	CHECK(info && field(info->tags, L"Artist") == L"Test Artist");
}

void shows_the_plugins_chapters() {
	fixture f;
	f.open(L"chapters.tegutest", "chapters");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	std::shared_ptr<const media_info> info = f.p->info();
	std::vector<info_field> chapters = {{L"0:00", L"Opening"}, {L"0:01", L"Second half"}};
	CHECK(info && info->chapters == chapters);
}

// The plugin's name and language for an audio track show with its number
void shows_the_name_of_an_audio_track() {
	fixture f;
	f.open(L"chapters.tegutest", "chapters");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	f.p->cycle_audio_track();
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::audio_track::named_label, 2, 2, std::wstring(L"Higher eng"))); }));
}

// A length the plugin corrects while the file plays replaces the one it gave at the start
void a_corrected_length_replaces_the_first() {
	fixture f;
	f.open(L"chapters.tegutest", "chapters");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	CHECK(f.p->duration() == 1.0);
	CHECK(test::wait_until([&] { return f.p->duration() == 2.0; }));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && field(info->file, ui_string(str::media_info::length)) == L"0:02");
}

void a_file_of_one_track_has_no_sub_tracks() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	CHECK(f.p->sub_track_count() == 0);
	CHECK(f.p->title() == L"tone " + format_ui_string(str::audio_track::label, 1, 2)); // the plugin's Title tag, and the first of its two tracks
	CHECK(f.p->info() && f.p->info()->sub_tracks.empty());
}

void shows_the_plugins_cover_art() {
	fixture f;
	f.open(L"songs.tegutest", "songs");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && info->cover.width == 16 && info->cover.height == 16);
	CHECK(info && !info->cover.empty() && info->cover.pixels[0] == 0xffff0000);

	// A file without video shows its cover art in the window
	std::wstring path = (f.folder.path / L"view.png").wstring();
	CHECK(test::wait_until([&] { return f.p->save_view(path) && red(middle_pixel(read_png(path.c_str()))) > 200; }));
	uint32_t pixel = middle_pixel(read_png(path.c_str()));
	CHECK(green(pixel) < 50 && (pixel & 0xff) < 50);
}

void seeks_to_the_frame_at_the_time() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	f.p->set_paused(true);
	f.p->seek(1.5, seek_mode::exact);

	// Frames last 40 ms, and the one from 1.48 s shows at 1.5 s
	CHECK(test::wait_until([&] { return std::fabs(f.p->frame_time() - 1.48) < 0.001; }));
}

// The seek mode the plugin heard of with the one seek, which it reports as info
std::wstring seek_mode_heard(fixture& f, seek_mode mode) {
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	f.p->set_paused(true);
	f.p->seek(1.0, mode);
	std::wstring heard;
	CHECK(test::wait_until([&] {
		std::shared_ptr<const media_info> info = f.p->info();
		heard = info ? field(info->file, L"Seek mode") : L"";
		return !heard.empty();
	}));
	return heard;
}

void a_fast_seek_reaches_the_plugin_as_fast() {
	fixture f;
	CHECK(seek_mode_heard(f, seek_mode::fast) == L"fast");
}

void an_exact_seek_reaches_the_plugin_as_exact() {
	fixture f;
	CHECK(seek_mode_heard(f, seek_mode::exact) == L"exact");
}

void a_plugin_without_seek_modes_still_seeks() {
	CHECK(SetEnvironmentVariableW(L"TEGU_TEST_NO_SEEK_MODE", L"1"));
	{
		fixture f;
		CHECK(seek_mode_heard(f, seek_mode::fast) == L"none");

		CHECK(test::wait_until([&] { return std::fabs(f.p->frame_time() - 1.0) < 0.001; }));
	}
	SetEnvironmentVariableW(L"TEGU_TEST_NO_SEEK_MODE", nullptr);
}

void shows_the_statistics_the_plugin_posts() {
	fixture f;
	f.open(L"details.tegutest", "details");
	CHECK(test::wait_until([&] { return f.p->statistics().bytes_read == 123456; }));
	playback_statistics st = f.p->statistics();
	CHECK(st.video_skipped >= 3);
	CHECK(st.video_decoded >= st.video_shown + 3); // the frames the plugin dropped count as decoded
	CHECK(st.video_format == "test_format");
	CHECK(st.gpu_decoding);
}

void shows_the_streams_the_plugin_describes_by_index() {
	fixture f;
	f.open(L"details.tegutest", "details");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	std::shared_ptr<const media_info> info = f.p->info();
	CHECK(info && info->streams.size() == 3);
	if (!info || info->streams.size() != 3)
		return;
	const std::wstring video = std::wstring(ui_string(str::media_info::video_kind));
	const std::wstring audio = std::wstring(ui_string(str::media_info::audio_kind));
	CHECK(info->streams[0].index == 0 && info->streams[0].kind == video && field(info->streams[0].fields, L"Codec") == L"Test video");
	CHECK(!field(info->streams[0].fields, ui_string(str::media_info::size)).empty());
	CHECK(info->streams[1].index == 1 && info->streams[1].kind == audio && field(info->streams[1].fields, L"Codec") == L"Test audio");
	CHECK(!field(info->streams[1].fields, ui_string(str::media_info::channels)).empty());
	CHECK(info->streams[2].index == 2 && info->streams[2].kind == audio && field(info->streams[2].fields, L"Codec") == L"Test commentary");

	// The streams that play are the first of each kind
	playback_statistics st = f.p->statistics();
	CHECK(st.video_stream == 0 && st.audio_stream == 1);
}

void a_seek_right_after_opening_plays_from_there() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	f.p->seek(1.5, seek_mode::exact);
	CHECK(test::wait_until([&] { return f.p->frame_time() >= 1.48; }));
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	CHECK(f.p->statistics().video_shown > 0);
}

void a_seek_after_the_end_shows_the_frame_there() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	f.p->seek(1.5, seek_mode::exact);
	CHECK(test::wait_until([&] { return std::fabs(f.p->frame_time() - 1.48) < 0.001; }));
}

// Frames drawn on the GPU show as the same frames given in memory do
void shows_frames_drawn_on_the_gpu(const char* mode, const char* format) {
	fixture f;
	uint32_t memory = middle_pixel_at(f, "tone", 1.0);
	uint32_t gpu = middle_pixel_at(f, mode, 1.0);
	CHECK(pixels_match(gpu, memory, 2));
	CHECK(!pixels_match(middle_pixel_at(f, mode, 0.4), gpu, 2));
	playback_statistics st = f.p->statistics();
	CHECK(st.gpu_decoding);
	CHECK(st.video_format == format);
}

void shows_bgra_frames_drawn_on_the_gpu() {
	shows_frames_drawn_on_the_gpu("gpu_bgra", "bgra");
}

void shows_10_bit_frames_drawn_on_the_gpu() {
	shows_frames_drawn_on_the_gpu("gpu_rgb10", "x2bgr10le");
}

void plays_gpu_frames_to_the_end() {
	fixture f;
	f.open(L"gpu.tegutest", "gpu_bgra");
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	CHECK(f.p->statistics().video_shown > 0);
}

void plays_nv12_and_p010_frames_on_the_gpu_to_the_end() {
	for (const char* mode : {"gpu_nv12", "gpu_p010"}) {
		fixture f;
		f.open(L"gpu.tegutest", mode);
		CHECK(test::wait_until([&] { return f.p->ended(); }));
		CHECK(f.p->statistics().video_shown > 0);
		CHECK(f.p->statistics().gpu_decoding);
	}
}

void seeks_through_nv12_frames_on_the_gpu() {
	fixture f;
	f.open(L"gpu.tegutest", "gpu_nv12");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	f.p->set_paused(true);
	for (double time : {1.0, 0.2, 1.6, 0.0}) {
		f.p->seek(time, seek_mode::exact);
		CHECK(test::wait_until([&] { return std::fabs(f.p->frame_time() - time) < 0.001; }));
	}
	CHECK(f.p->statistics().video_format == "nv12");
}

void switches_audio_tracks() {
	fixture f;
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	f.p->cycle_audio_track();
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::audio_track::label, 2, 2)); }));
}

void a_refused_file_shows_the_reason() {
	fixture f;
	f.open(L"no.tegutest", "fail_open");
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::player::cant_open, std::wstring(L"no.tegutest"), std::wstring(L"the test file says no"))); }));
}

void a_crash_while_opening_is_reported_and_the_next_file_plays() {
	fixture f;
	f.open(L"crash.tegutest", "crash_open");
	std::wstring reason = format_ui_string(str::plugin_process::stopped, std::wstring(L"Tegu test plugin"));
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::player::cant_open, std::wstring(L"crash.tegutest"), reason)); }));
	f.open(L"tone.tegutest", "tone");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
}

void a_hang_while_opening_is_reported() {
	fixture f;
	plugin_timeouts open_soon;
	open_soon.open_ms = 2000;
	f.set_timeouts(open_soon);
	f.open(L"hang.tegutest", "hang_open");
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::plugin_process::stopped_responding, std::wstring(L"Tegu test plugin"))); }));
	CHECK(!f.p->has_media());
}

void a_crash_while_playing_ends_the_file() {
	fixture f;
	f.open(L"late.tegutest", "crash_play");
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	std::wstring reason = format_ui_string(str::plugin_process::stopped, std::wstring(L"Tegu test plugin"));
	CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::player::stopped_playing, std::wstring(L"late.tegutest"), reason)); }));
	CHECK(!f.title_is_error(str::player::cant_open, L"late.tegutest"));
	CHECK(test::wait_until([&] { return f.p->ended(); }));
}

void a_plugin_that_keeps_crashing_is_left_out() {
	fixture f;
	CHECK(f.p->usable_plugins().size() == 1);
	for (int i = 0; i < 3; i++) {
		f.open(L"crash.tegutest", "crash_open");
		CHECK(test::wait_until([&] { return f.title_has(format_ui_string(str::plugin_process::stopped, std::wstring(L"Tegu test plugin"))); }));
	}
	CHECK(f.p->usable_plugins().empty());

	// No plugin plays the file now
	f.open(L"tone.tegutest", "tone");
	CHECK(f.p->handler().empty());
	CHECK(test::wait_until([&] { return f.title_is_error(str::player::cant_open, L"tone.tegutest"); }));
	CHECK(!f.title_has(L"Tegu test plugin"));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: plugin_player_test <folder holding tegu_test_plugin.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"plays_a_file_through_its_plugin", plays_a_file_through_its_plugin},
		{"a_short_stall_plays_without_a_gap", a_short_stall_plays_without_a_gap},
		{"a_stall_longer_than_the_stream_buffer_is_heard", a_stall_longer_than_the_stream_buffer_is_heard},
		{"repeat_plays_the_plugins_own_loop", repeat_plays_the_plugins_own_loop},
		{"turning_repeat_off_ends_the_pass_that_plays", turning_repeat_off_ends_the_pass_that_plays},
		{"a_file_for_a_plugin_the_player_lacks_fails_to_open", a_file_for_a_plugin_the_player_lacks_fails_to_open},
		{"a_file_no_plugin_claims_fails_to_open", a_file_no_plugin_claims_fails_to_open},
		{"a_layout_of_the_plugins_own_order_plays_each_channel_on_its_speaker", a_layout_of_the_plugins_own_order_plays_each_channel_on_its_speaker},
		{"speaker_layout_override_plays_the_chosen_layout", speaker_layout_override_plays_the_chosen_layout},
		{"speaker_settings_apply_while_playing", speaker_settings_apply_while_playing},
		{"binaural_layout_skips_virtualization_and_crossfeed", binaural_layout_skips_virtualization_and_crossfeed},
		{"surround_is_virtualized_without_a_gap", surround_is_virtualized_without_a_gap},
		{"replay_gain_tags_set_the_level_while_playing", replay_gain_tags_set_the_level_while_playing},
		{"the_audio_delay_moves_the_clock_and_video_follows", the_audio_delay_moves_the_clock_and_video_follows},
		{"a_channel_of_unknown_position_is_silent", a_channel_of_unknown_position_is_silent},
		{"more_than_two_channels_without_speakers_fail_to_open", more_than_two_channels_without_speakers_fail_to_open},
		{"the_users_settings_reach_the_plugin", the_users_settings_reach_the_plugin},
		{"a_plugin_without_values_has_its_defaults", a_plugin_without_values_has_its_defaults},
		{"a_settings_change_reaches_the_open_file", a_settings_change_reaches_the_open_file},
		{"opens_the_sub_track_asked_for", opens_the_sub_track_asked_for},
		{"a_file_of_one_track_has_no_sub_tracks", a_file_of_one_track_has_no_sub_tracks},
		{"shows_the_plugins_cover_art", shows_the_plugins_cover_art},
		{"shows_a_sub_tracks_own_cover_art", shows_a_sub_tracks_own_cover_art},
		{"shows_the_plugins_chapters", shows_the_plugins_chapters},
		{"shows_the_name_of_an_audio_track", shows_the_name_of_an_audio_track},
		{"a_corrected_length_replaces_the_first", a_corrected_length_replaces_the_first},
		{"seeks_to_the_frame_at_the_time", seeks_to_the_frame_at_the_time},
		{"a_fast_seek_reaches_the_plugin_as_fast", a_fast_seek_reaches_the_plugin_as_fast},
		{"an_exact_seek_reaches_the_plugin_as_exact", an_exact_seek_reaches_the_plugin_as_exact},
		{"a_plugin_without_seek_modes_still_seeks", a_plugin_without_seek_modes_still_seeks},
		{"shows_the_statistics_the_plugin_posts", shows_the_statistics_the_plugin_posts},
		{"shows_the_streams_the_plugin_describes_by_index", shows_the_streams_the_plugin_describes_by_index},
		{"a_seek_right_after_opening_plays_from_there", a_seek_right_after_opening_plays_from_there},
		{"a_seek_after_the_end_shows_the_frame_there", a_seek_after_the_end_shows_the_frame_there},
		{"shows_bgra_frames_drawn_on_the_gpu", shows_bgra_frames_drawn_on_the_gpu},
		{"shows_10_bit_frames_drawn_on_the_gpu", shows_10_bit_frames_drawn_on_the_gpu},
		{"plays_gpu_frames_to_the_end", plays_gpu_frames_to_the_end},
		{"plays_nv12_and_p010_frames_on_the_gpu_to_the_end", plays_nv12_and_p010_frames_on_the_gpu_to_the_end},
		{"seeks_through_nv12_frames_on_the_gpu", seeks_through_nv12_frames_on_the_gpu},
		{"switches_audio_tracks", switches_audio_tracks},
		{"a_refused_file_shows_the_reason", a_refused_file_shows_the_reason},
		{"a_crash_while_opening_is_reported_and_the_next_file_plays", a_crash_while_opening_is_reported_and_the_next_file_plays},
		{"a_hang_while_opening_is_reported", a_hang_while_opening_is_reported},
		{"a_crash_while_playing_ends_the_file", a_crash_while_playing_ends_the_file},
		{"a_plugin_that_keeps_crashing_is_left_out", a_plugin_that_keeps_crashing_is_left_out},
		{"an_idle_plugin_process_stops", an_idle_plugin_process_stops},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
