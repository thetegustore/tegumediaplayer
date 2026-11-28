// The FFmpeg plugin, checked against FFmpeg's own decoders and through the player. The plugin process
// is this program, run with plugin_host_argument. The audio goes to memory and the window stays
// hidden.
//
//   ffmpeg_plugin_test <folder of the test media>

#include "audio/capture_output.hpp"
#include "export/plugin_pcm_source.hpp"
#include "player/player.hpp"
#include "plugins/plugin_host.hpp"
#include "plugins/plugin_media_info.hpp"
#include "plugins/plugin_process.hpp"
#include "support/ac3_file.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/ffmpeg_reference.hpp"
#include "support/played_audio.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "support/wait.hpp"
#include "util/png_file.hpp"
#include "util/utf8.hpp"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <numbers>
#include <optional>

using namespace tegu;

namespace {

std::filesystem::path media_folder;

constexpr const char* plugin_id = test::ffmpeg_plugin_id;
constexpr int output_rate = 48000;

const wchar_t* const test_files[] = {L"tagged.m4a", L"tagged.opus", L"short.mkv", L"small_frames.adx", L"two_tracks.mka"};

std::wstring media(const wchar_t* name) {
	return (media_folder / name).wstring();
}

// A player with the FFmpeg plugin in a hidden window, whose audio goes to memory
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	capture_output* output = nullptr;
	std::unique_ptr<player> p;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		auto capture = std::make_unique<capture_output>(audio_output::format{output_rate, 2, 3});
		output = capture.get();
		p = std::make_unique<player>(window, window, std::move(capture));
		p->set_plugins(test::ffmpeg_plugin(), test::executable_path(), {});
	}

	~fixture() {
		p.reset();
		DestroyWindow(window);
	}

	// Opens the file with the plugin, and waits until it plays
	void open(const wchar_t* name) {
		p->open(media(name), 0, plugin_id);
		CHECK(test::wait_until([&] { return p->has_media(); }));
	}
};

struct everything {
	pcm_source::format format;
	std::vector<float> samples;
};

std::optional<everything> read_all(pcm_source& source) {
	everything result{source.pcm_format(), {}};
	std::vector<float> chunk(4096 * size_t(std::max(result.format.channels, 1)));
	for (;;) {
		size_t read = 0;
		if (!source.read(chunk.data(), 4096, read)) {
			std::fprintf(stderr, "  reading failed: %s\n", source.error().c_str());
			return std::nullopt;
		}
		if (read == 0)
			return result;
		result.samples.insert(result.samples.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(read) * result.format.channels);
	}
}

void each_file_decodes_to_the_same_samples() {
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;
	for (const wchar_t* name : test_files) {
		std::string error;
		std::optional<test::ffmpeg_audio> expected = test::decode_with_ffmpeg(media(name));
		std::unique_ptr<plugin_pcm_source> plugin = plugin_pcm_source::open(test::executable_path(), plugins.front(), {}, media(name), 0, -1, error);
		CHECK(expected && plugin);
		if (!expected || !plugin)
			continue;
		std::optional<everything> got = read_all(*plugin);
		CHECK(got.has_value());
		if (!got)
			continue;
		CHECK(got->format.sample_rate == expected->sample_rate);
		CHECK(got->format.speakers == expected->speakers);
		CHECK(got->samples.size() == expected->samples.size());
		float worst = 0;
		for (size_t i = 0; i < std::min(got->samples.size(), expected->samples.size()); i++)
			worst = std::max(worst, std::fabs(got->samples[i] - expected->samples[i]));
		CHECK(worst == 0);
		if (worst != 0 || got->samples.size() != expected->samples.size())
			std::fprintf(stderr, "  %ls: %zu samples against %zu, off by %g\n", name, got->samples.size(), expected->samples.size(), double(worst));
	}
}

struct shown_frame {
	double time = NAN;
	pixel_image image;
};

// The frame shown after an exact seek to the time, while paused, once it is the frame that starts at
// the expected time
shown_frame frame_after_seek(fixture& f, double time, double expected_time) {
	f.p->set_paused(true);
	f.p->seek(time, seek_mode::exact);
	CHECK(test::wait_until([&] { return std::fabs(f.p->frame_time() - expected_time) < 1e-6; }));
	shown_frame shown{f.p->frame_time(), {}};
	std::wstring path = (f.folder.path / L"frame.png").wstring();
	CHECK(f.p->save_frame(path));
	shown.image = read_png(path.c_str());
	return shown;
}

int largest_difference(const pixel_image& a, const pixel_image& b) {
	if (a.width != b.width || a.height != b.height || a.empty())
		return 256;
	int worst = 0;
	for (size_t i = 0; i < a.pixels.size(); i++) {
		for (int shift = 0; shift < 24; shift += 8)
			worst = std::max(worst, std::abs(int((a.pixels[i] >> shift) & 0xFF) - int((b.pixels[i] >> shift) & 0xFF)));
	}
	return worst;
}

// short.mkv has 25 frames a second, so an exact seek shows the frame that starts at or before the
// time. The frames match those decoded in software, as hardware decoding may be off or missing.
void exact_seeks_show_the_frame_at_the_time() {
	constexpr double times[] = {0.0, 0.43, 1.0, 1.61};
	constexpr double frame_rate = 25;
	auto frame_start = [&](double time) { return std::floor(time * frame_rate + 1e-6) / frame_rate; };
	std::vector<shown_frame> software;
	{
		fixture f;
		f.p->set_plugin_settings({{plugin_id, {{"hardware_decoding", "0"}}}});
		f.open(L"short.mkv");
		for (double t : times)
			software.push_back(frame_after_seek(f, t, frame_start(t)));
	}
	fixture f;
	f.open(L"short.mkv");
	for (size_t i = 0; i < std::size(times); i++) {
		double expected_time = frame_start(times[i]);
		shown_frame got = frame_after_seek(f, times[i], expected_time);
		CHECK(std::fabs(got.time - expected_time) < 1e-6);
		CHECK(std::fabs(software[i].time - expected_time) < 1e-6);
		int difference = largest_difference(got.image, software[i].image);
		CHECK(difference <= 2);
		if (difference > 2 || std::fabs(got.time - expected_time) >= 1e-6)
			std::fprintf(stderr, "  at %g: frame %g against %g, pixels off by %d from software\n", times[i], got.time, expected_time, difference);
	}
}

// The first sample above silence in the recording, which is where the file's audio starts
size_t first_sound(const std::vector<float>& samples) {
	for (size_t i = 0; i < samples.size(); i++) {
		if (std::fabs(samples[i]) > 1e-4f)
			return i / 2 * 2;
	}
	return samples.size();
}

// The file lasts half a second at the output's rate, so the output passes two joins. Each pass plays
// the same samples as the first, as long as the reference decoder says the file is.
void repeat_plays_the_same_passes_without_a_gap() {
	std::optional<test::ffmpeg_audio> all = test::decode_with_ffmpeg(media(L"tagged.opus"));
	CHECK(all && all->sample_rate == output_rate && !all->speakers.empty());
	if (!all || all->sample_rate != output_rate || all->speakers.empty())
		return;
	size_t pass = all->samples.size() / all->speakers.size() * 2; // in the output's stereo samples

	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.open(L"tagged.opus");
	CHECK(test::play_for(*f.output, 1.7));
	std::vector<float> recorded = f.output->stop_recording();
	CHECK(f.p->statistics().audio_gaps == 0);
	size_t start = first_sound(recorded);
	CHECK(recorded.size() >= start + 3 * pass);
	if (recorded.size() < start + 3 * pass)
		return;
	float worst = 0;
	for (size_t i = 0; i < 2 * pass; i++)
		worst = std::max(worst, std::fabs(recorded[start + pass + i] - recorded[start + i]));
	CHECK(worst < 1e-5f);
	if (worst >= 1e-5f)
		std::fprintf(stderr, "  the passes are off by %g\n", double(worst));
}

// The loop test files hold a stereo sweep at 48 kHz that loops from sample 9000 to the sample before
// 21000, as tools/make_loop_media.py makes them
constexpr size_t loop_start = 9000;
constexpr size_t loop_end = 21000;

struct loop_file {
	const wchar_t* name;
	size_t end; // the first sample after the loop
};

const loop_file loop_files[] = {
	{L"loop.ogg", loop_end},
	{L"loop.opus", loop_end},
	{L"loop.flac", loop_end},
	{L"loop_to_end.flac", 28800},
	{L"loop.wav", loop_end},
	{L"loop.adx", loop_end},
};

// The loop's start is decoded from the file's start, as the reference is, so even lossy codecs give
// the same samples
constexpr float loop_tolerance = 1e-6f;

// The whole file, decoded by the reference decoder
std::vector<float> reference_samples(const wchar_t* name) {
	std::optional<test::ffmpeg_audio> all = test::decode_with_ffmpeg(media(name));
	CHECK(all.has_value());
	return all ? all->samples : std::vector<float>();
}

// Where in the recording the frames of the reference from the frame on begin, as the recording starts
// with silence
std::optional<size_t> find_in_recording(const std::vector<float>& recording, const std::vector<float>& reference, size_t from_frame) {
	constexpr size_t probe = 512;
	if (reference.size() < (from_frame + probe) * 2)
		return std::nullopt;
	std::optional<size_t> best;
	double best_sum = 1e-3;
	for (size_t at = 0; at + probe * 2 <= recording.size(); at += 2) {
		double sum = 0;
		for (size_t i = 0; i < probe * 2 && sum < best_sum; i++)
			sum += std::fabs(recording[at + i] - reference[from_frame * 2 + i]) / (probe * 2);
		if (sum < best_sum) {
			best_sum = sum;
			best = at;
		}
	}
	return best;
}

// What playing from the frame should give with repeat on: on to the loop's end, then the loop twice
std::vector<float> looped(const std::vector<float>& reference, size_t from_frame, size_t start, size_t end) {
	std::vector<float> expected(reference.begin() + std::ptrdiff_t(from_frame * 2), reference.begin() + std::ptrdiff_t(end * 2));
	for (int pass = 0; pass < 2; pass++)
		expected.insert(expected.end(), reference.begin() + std::ptrdiff_t(start * 2), reference.begin() + std::ptrdiff_t(end * 2));
	return expected;
}

// Compares the recording from the offset with what was expected, and reports where it differs most
bool plays_as_expected(const std::vector<float>& recording, size_t offset, const std::vector<float>& expected, float tolerance, const wchar_t* name) {
	if (recording.size() < offset + expected.size()) {
		std::fprintf(stderr, "  %ls: recorded %zu samples from %zu, needs %zu\n", name, recording.size() - offset, offset, expected.size());
		return false;
	}
	float worst = 0;
	size_t worst_at = 0;
	size_t first_off = expected.size();
	for (size_t i = 0; i < expected.size(); i++) {
		float difference = std::fabs(recording[offset + i] - expected[i]);
		if (difference > tolerance && first_off == expected.size())
			first_off = i / 2;
		if (difference > worst) {
			worst = difference;
			worst_at = i / 2;
		}
	}
	if (worst > tolerance)
		std::fprintf(stderr, "  %ls: off by %g at frame %zu of %zu, first off at frame %zu\n", name, double(worst), worst_at, expected.size() / 2, first_off);
	return worst <= tolerance;
}

// With repeat on, each file plays to its loop's end and then the loop, joined to the sample
void each_loop_joins_to_the_sample() {
	for (const loop_file& file : loop_files) {
		std::vector<float> reference = reference_samples(file.name);
		fixture f;
		f.p->set_repeat(true);
		f.output->start_recording();
		f.open(file.name);
		CHECK(test::play_for(*f.output, 2.2));
		std::vector<float> recording = f.output->stop_recording();
		std::optional<size_t> offset = find_in_recording(recording, reference, 0);
		CHECK(offset.has_value());
		if (offset)
			CHECK(plays_as_expected(recording, *offset, looped(reference, 0, loop_start, file.end), loop_tolerance, file.name));
		CHECK(f.p->statistics().audio_gaps == 0);
	}
}

// A seek into the loop goes on looping, here an exact seek from the open
void a_seek_into_the_loop_goes_on_looping() {
	constexpr size_t seek_frame = 14400; // 0.3 s
	std::vector<float> reference = reference_samples(L"loop.flac");
	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.p->open(media(L"loop.flac"), double(seek_frame) / output_rate, plugin_id);
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	CHECK(test::play_for(*f.output, 1.5));
	std::vector<float> recording = f.output->stop_recording();
	std::optional<size_t> offset = find_in_recording(recording, reference, seek_frame);
	CHECK(offset.has_value());
	if (offset)
		CHECK(plays_as_expected(recording, *offset, looped(reference, seek_frame, loop_start, loop_end), loop_tolerance, L"loop.flac after a seek"));
}

// Turning repeat off after the first join ends the file at the end of the pass that plays
void turning_repeat_off_ends_at_the_end_of_the_pass() {
	std::vector<float> reference = reference_samples(L"loop.flac");
	fixture f;
	f.p->set_repeat(true);
	f.output->start_recording();
	f.open(L"loop.flac");
	CHECK(test::play_for(*f.output, 0.7)); // past the first join, at 0.44 s
	f.p->set_repeat(false);
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	Sleep(200);
	std::vector<float> recording = f.output->stop_recording();
	std::optional<size_t> offset = find_in_recording(recording, reference, 0);
	CHECK(offset.has_value());
	if (!offset)
		return;

	// The sound stops at a loop's end, after some number of passes. The sweep's last samples before
	// the end can be near silence, so the end found may come a few frames early.
	size_t last = recording.size();
	while (last > *offset && std::fabs(recording[last - 1]) < 1e-6f)
		last--;
	size_t played = (last - *offset) / 2;
	size_t length = loop_end - loop_start;
	size_t past = played > loop_end ? (played - loop_end) % length : 0;
	bool at_a_loop_end = played > loop_end && (past == 0 || length - past <= 4);
	CHECK(at_a_loop_end);
	if (!at_a_loop_end)
		std::fprintf(stderr, "  played %zu frames, which isn't the end of a pass\n", played);
}

// Zero crossings of the left channel, as a tone's frequency
double frequency(const std::vector<float>& samples) {
	int crossings = 0;
	for (size_t i = 2; i < samples.size(); i += 2) {
		if ((samples[i - 2] < 0) != (samples[i] < 0))
			crossings++;
	}
	return double(crossings) / 2 / (double(samples.size() / 2) / output_rate);
}

// The file's first track is English at 440 Hz and its second Japanese at 880 Hz
void the_audio_track_in_the_users_language_plays() {
	fixture f;
	f.p->set_audio_languages({"jpn"});
	f.output->start_recording();
	f.open(L"two_tracks.mka");
	CHECK(test::play_for(*f.output, 0.8));
	std::vector<float> recorded = f.output->stop_recording();
	CHECK(f.p->title().find(L"[audio 2/2 jpn]") != std::wstring::npos);
	size_t start = first_sound(recorded);
	std::vector<float> sound(recorded.begin() + std::ptrdiff_t(std::min(start, recorded.size())), recorded.end());
	double hz = frequency(sound);
	CHECK(std::fabs(hz - 880) < 40);
	if (std::fabs(hz - 880) >= 40)
		std::fprintf(stderr, "  plays %g Hz\n", hz);
}

// Turning hardware decoding off while a video plays goes on from the same place, decoded in software
double rms(const std::vector<float>& samples) {
	double sum = 0;
	for (float s : samples)
		sum += double(s) * s;
	return samples.empty() ? 0 : std::sqrt(sum / double(samples.size()));
}

// AC-3 with a dynamic range word of -6 dB in every frame decodes through the plugin to the samples
// FFmpeg's decoder gives with its drc_scale at 0 and at 1, for compression off and on. FFmpeg's own
// decodes differ by the word, which shows the file carries it.
void ac3_compression_decodes_as_ffmpegs() {
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"compressed.ac3";
	CHECK(test::write_ac3_with_dynamic_range(path, 0xE0, 40));

	std::optional<test::ffmpeg_audio> full = test::decode_with_ffmpeg(path, {{"drc_scale", "0"}});
	std::optional<test::ffmpeg_audio> compressed = test::decode_with_ffmpeg(path, {{"drc_scale", "1"}});
	CHECK(full && compressed);
	if (!full || !compressed)
		return;
	CHECK(std::fabs(rms(compressed->samples) / rms(full->samples) - 0.5) < 0.01);

	for (bool compress : {false, true}) {
		std::string error;
		std::unique_ptr<plugin_pcm_source> plugin = plugin_pcm_source::open(test::executable_path(), plugins.front(), {"1", compress ? "1" : "0"}, path.wstring(), 0, -1, error);
		CHECK(plugin != nullptr);
		if (!plugin)
			continue;
		std::optional<everything> got = read_all(*plugin);
		const std::vector<float>& expected = compress ? compressed->samples : full->samples;
		CHECK(got && got->samples == expected);
	}
}

// Turning compression on while AC-3 plays halves the level of a stream whose word is -6 dB
void ac3_compression_turns_on_while_playing() {
	fixture f;
	std::filesystem::path path = f.folder.path / L"compressed.ac3";
	CHECK(test::write_ac3_with_dynamic_range(path, 0xE0, 40));
	f.p->set_limiter(false);
	f.p->set_repeat(true);
	f.p->open(path.wstring(), 0, plugin_id);
	CHECK(test::wait_until([&] { return f.p->has_media(); }));

	auto level = [&] {
		CHECK(test::play_for(*f.output, 0.3));
		return rms(test::record(*f.output, 0.2));
	};
	double full = level();
	CHECK(full > 0.05);
	// The audio the player already holds plays out first
	f.p->set_plugin_settings({{plugin_id, {{"compress_dynamic_range", "1"}}}});
	bool halved = false;
	for (int i = 0; i < 10 && !halved; i++)
		halved = std::fabs(level() / full - 0.5) < 0.01;
	CHECK(halved);
}

void hardware_decoding_turns_off_while_playing() {
	fixture f;
	f.open(L"short.mkv");
	CHECK(test::wait_until([&] { return f.p->frame_time() > 0.3; }));
	f.p->set_plugin_settings({{plugin_id, {{"hardware_decoding", "0"}}}});
	double previous = f.p->frame_time();
	bool rising = true;
	CHECK(test::wait_until([&] {
		double now = f.p->frame_time();
		rising = rising && !(now < previous - 1e-6);
		previous = now;
		return now > 0.8;
	}));
	CHECK(rising);
	CHECK(test::wait_until([&] { return !f.p->statistics().gpu_decoding; }));
}

// Encodes an Ogg/Opus file with channel mapping family 2 (1st-order AmbiX, optionally with a
// head-locked extra stereo pair) using FFmpeg's libopus encoder.
bool write_opus_ambisonic(const std::filesystem::path& path, bool extra_stereo, double duration_s, double ambi_hz, double extra_l_hz, double extra_r_hz) {
	const AVCodec* encoder = avcodec_find_encoder_by_name("libopus");
	if (!encoder)
		return false;

	AVFormatContext* raw_fmt = nullptr;
	std::string utf8 = to_utf8(path.wstring());
	if (avformat_alloc_output_context2(&raw_fmt, nullptr, "ogg", utf8.c_str()) < 0 || !raw_fmt)
		return false;
	av::format_context_ptr fmt(raw_fmt);

	AVStream* stream = avformat_new_stream(fmt.get(), nullptr);
	if (!stream)
		return false;

	av::codec_context_ptr codec(avcodec_alloc_context3(encoder));
	if (!codec)
		return false;

	const char* layout_str = extra_stereo ? "ambisonic 1+stereo" : "ambisonic 1";
	if (av_channel_layout_from_string(&codec->ch_layout, layout_str) < 0)
		return false;
	codec->sample_rate = output_rate;
	codec->sample_fmt = AV_SAMPLE_FMT_FLT;
	codec->time_base = {1, output_rate};
	codec->bit_rate = extra_stereo ? 384000 : 256000;

	AVDictionary* opts = nullptr;
	av_dict_set(&opts, "mapping_family", "2", 0);
	int opened = avcodec_open2(codec.get(), encoder, &opts);
	av_dict_free(&opts);
	if (opened < 0)
		return false;

	if (avcodec_parameters_from_context(stream->codecpar, codec.get()) < 0)
		return false;
	stream->time_base = codec->time_base;

	if (avio_open(&fmt->pb, utf8.c_str(), AVIO_FLAG_WRITE) < 0)
		return false;
	if (avformat_write_header(fmt.get(), nullptr) < 0)
		return false;

	av::frame_ptr frame(av_frame_alloc());
	av::packet_ptr packet(av_packet_alloc());
	int frame_size = codec->frame_size > 0 ? codec->frame_size : 960;
	int channels = codec->ch_layout.nb_channels;
	int64_t total_frames = int64_t(duration_s * output_rate);

	auto drain_packets = [&]() {
		for (;;) {
			int r = avcodec_receive_packet(codec.get(), packet.get());
			if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
				return true;
			if (r < 0)
				return false;
			av_packet_rescale_ts(packet.get(), codec->time_base, stream->time_base);
			packet->stream_index = stream->index;
			bool ok = av_interleaved_write_frame(fmt.get(), packet.get()) >= 0;
			av_packet_unref(packet.get());
			if (!ok)
				return false;
		}
	};

	for (int64_t pts = 0; pts < total_frames; pts += frame_size) {
		av_frame_unref(frame.get());
		frame->format = codec->sample_fmt;
		frame->sample_rate = output_rate;
		frame->nb_samples = int(std::min<int64_t>(frame_size, total_frames - pts));
		if (av_channel_layout_copy(&frame->ch_layout, &codec->ch_layout) < 0)
			return false;
		if (av_frame_get_buffer(frame.get(), 0) < 0)
			return false;
		frame->pts = pts;

		auto* data = reinterpret_cast<float*>(frame->data[0]);
		for (int i = 0; i < frame->nb_samples; i++) {
			double t = double(pts + i) / output_rate;
			float ambi = ambi_hz > 0 ? float(0.25 * std::sin(2.0 * std::numbers::pi * ambi_hz * t)) : 0.0f;
			// Front source in AmbiX ACN/SN3D: W = 1, X = 1 (channels 0 and 3)
			data[i * channels + 0] = ambi;
			data[i * channels + 1] = 0.0f;
			data[i * channels + 2] = 0.0f;
			data[i * channels + 3] = ambi;
			if (extra_stereo) {
				data[i * channels + 4] = extra_l_hz > 0 ? float(0.35 * std::sin(2.0 * std::numbers::pi * extra_l_hz * t)) : 0.0f;
				data[i * channels + 5] = extra_r_hz > 0 ? float(0.35 * std::sin(2.0 * std::numbers::pi * extra_r_hz * t)) : 0.0f;
			}
		}
		if (avcodec_send_frame(codec.get(), frame.get()) < 0 || !drain_packets())
			return false;
	}
	if (avcodec_send_frame(codec.get(), nullptr) < 0 || !drain_packets())
		return false;
	if (av_write_trailer(fmt.get()) < 0)
		return false;
	avio_closep(&fmt->pb);
	return true;
}

// Measures the magnitude of a single tone frequency in one channel of an interleaved stereo signal
// (normalized Goertzel / DFT bin amplitude)
double tone_amplitude(const std::vector<float>& samples, size_t start_frame, size_t frames, size_t channel, double hz) {
	if (frames == 0 || (start_frame + frames) * 2 > samples.size())
		return 0.0;
	double re = 0.0, im = 0.0;
	double w = 2.0 * std::numbers::pi * hz / double(output_rate);
	for (size_t i = 0; i < frames; i++) {
		double s = double(samples[(start_frame + i) * 2 + channel]);
		re += s * std::cos(w * double(i));
		im += s * std::sin(w * double(i));
	}
	return 2.0 * std::hypot(re, im) / double(frames);
}

// The FFmpeg plugin describes an AmbiX file's order, ordering, normalization, and extra stereo as
// FFmpeg reports them
void ambix_file_reports_order_ordering_and_normalization() {
	test::temporary_folder folder;
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;

	for (bool extra_stereo : {false, true}) {
		std::filesystem::path path = folder.path / (extra_stereo ? L"ambix_extra.opus" : L"ambix.opus");
		CHECK(write_opus_ambisonic(path, extra_stereo, 0.3, 440.0, extra_stereo ? 1500.0 : 0.0, 0.0));

		// Check what FFmpeg itself reports for the file
		AVFormatContext* raw = nullptr;
		CHECK(avformat_open_input(&raw, to_utf8(path.wstring()).c_str(), nullptr, nullptr) >= 0);
		if (!raw)
			continue;
		av::format_context_ptr fmt(raw);
		CHECK(avformat_find_stream_info(fmt.get(), nullptr) >= 0);
		int idx = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
		CHECK(idx >= 0);
		if (idx < 0)
			continue;
		const AVChannelLayout& ff_layout = fmt->streams[idx]->codecpar->ch_layout;
		int ff_order = av_channel_layout_ambisonic_order(&ff_layout);
		CHECK(ff_layout.order == AV_CHANNEL_ORDER_AMBISONIC);
		CHECK(ff_order == 1);
		CHECK(ff_layout.nb_channels == (extra_stereo ? 6 : 4));

		// Open through the FFmpeg plugin and verify plugin_media::ambisonic matches FFmpeg
		plugin_process proc(test::executable_path(), plugins.front().path, {});
		CHECK(proc.start());
		if (!proc.running())
			continue;
		open_payload payload = {};
		std::string utf8_path = to_utf8(path.wstring());
		std::vector<uint8_t> open_bytes(sizeof(payload) + utf8_path.size());
		std::memcpy(open_bytes.data(), &payload, sizeof(payload));
		std::memcpy(open_bytes.data() + sizeof(payload), utf8_path.data(), utf8_path.size());
		CHECK(proc.send(plugin_command::open, open_bytes.data(), uint32_t(open_bytes.size())));
		plugin_file_messages messages;
		std::optional<plugin_process::reply> opened = wait_for_open(proc, nullptr, messages);
		CHECK(opened.has_value() && opened->type == plugin_reply::opened);
		CHECK(messages.has_media());
		if (messages.has_media()) {
			const ambisonic_format& amb = messages.media().ambisonic;
			CHECK(amb.order == ff_order);
			CHECK(amb.ordering == TEGU_AMBISONIC_ORDER_ACN);
			CHECK(amb.normalization == TEGU_AMBISONIC_NORM_SN3D);
			CHECK(amb.extra_stereo == extra_stereo);
			CHECK(messages.media().channels == ff_layout.nb_channels);
		}
		proc.send(plugin_command::close);
		proc.stop();
	}
}

// An Opus file with channel mapping family 2 and its extra stereo pair plays the pair as plain
// stereo beside the rendered ambisonics
void opus_family2_extra_stereo_plays_as_plain_stereo_beside_ambisonics() {
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"family2_extra.opus";
	// Front 440 Hz tone in ambisonics (renders to both L and R) + 1500 Hz on extra stereo L ONLY
	CHECK(write_opus_ambisonic(path, true, 0.8, 440.0, 1500.0, 0.0));

	fixture f;
	f.output->start_recording();
	f.p->open(path.wstring(), 0, plugin_id);
	CHECK(test::wait_until([&] { return f.p->has_media(); }));
	CHECK(test::wait_until([&] { return f.p->ended(); }));
	Sleep(100);
	std::vector<float> recorded = f.output->stop_recording();

	size_t start = first_sound(recorded) / 2;
	size_t total_frames = recorded.size() / 2;
	// Analyze steady-state middle window (skipping Opus pre-skip/onset and end fade)
	size_t win_start = start + 4800;
	size_t win_frames = 19200; // 0.4 s
	CHECK(total_frames >= win_start + win_frames);
	if (total_frames < win_start + win_frames)
		return;

	double l_440 = tone_amplitude(recorded, win_start, win_frames, 0, 440.0);
	double r_440 = tone_amplitude(recorded, win_start, win_frames, 1, 440.0);
	double l_1500 = tone_amplitude(recorded, win_start, win_frames, 0, 1500.0);
	double r_1500 = tone_amplitude(recorded, win_start, win_frames, 1, 1500.0);

	// Rendered front ambisonics plays on both ears symmetrically
	CHECK(l_440 > 0.05 && r_440 > 0.05);
	CHECK(std::fabs(l_440 - r_440) < std::max(l_440, r_440) * 0.25);

	// Extra stereo L plays cleanly on L only, without HRTF crosstalk into R
	CHECK(l_1500 > 0.15);
	CHECK(r_1500 < l_1500 * 0.05);
	if (r_1500 >= l_1500 * 0.05 || l_440 <= 0.05 || r_440 <= 0.05 || l_1500 <= 0.15)
		std::fprintf(stderr, "  440 Hz: L=%g R=%g; 1500 Hz (extra L): L=%g R=%g\n", l_440, r_440, l_1500, r_1500);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: ffmpeg_plugin_test <folder of the test media>\n");
		return 2;
	}
	media_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"each_file_decodes_to_the_same_samples", each_file_decodes_to_the_same_samples},
		{"exact_seeks_show_the_frame_at_the_time", exact_seeks_show_the_frame_at_the_time},
		{"repeat_plays_the_same_passes_without_a_gap", repeat_plays_the_same_passes_without_a_gap},
		{"the_audio_track_in_the_users_language_plays", the_audio_track_in_the_users_language_plays},
		{"hardware_decoding_turns_off_while_playing", hardware_decoding_turns_off_while_playing},
		{"ac3_compression_decodes_as_ffmpegs", ac3_compression_decodes_as_ffmpegs},
		{"ac3_compression_turns_on_while_playing", ac3_compression_turns_on_while_playing},
		{"each_loop_joins_to_the_sample", each_loop_joins_to_the_sample},
		{"a_seek_into_the_loop_goes_on_looping", a_seek_into_the_loop_goes_on_looping},
		{"turning_repeat_off_ends_at_the_end_of_the_pass", turning_repeat_off_ends_at_the_end_of_the_pass},
		{"ambix_file_reports_order_ordering_and_normalization", ambix_file_reports_order_ordering_and_normalization},
		{"opus_family2_extra_stereo_plays_as_plain_stereo_beside_ambisonics", opus_family2_extra_stereo_plays_as_plain_stereo_beside_ambisonics},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
