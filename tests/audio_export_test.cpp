// Exporting audio to each format the FFmpeg plugin writes: the length, rate and channels that come out,
// the samples of the lossless formats, the tags and cover art that stay, and the same files as the
// exports made before the plugin wrote them. The plugin processes are this program, run with
// plugin_host_argument.
//
//   audio_export_test <tests/media> <tests/media_reference_exports.json>

#include "export/audio_export.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/ffmpeg_reference.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/sample_digest.hpp"
#include "support/temporary_folder.hpp"

#include <nlohmann/json.hpp>

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <numbers>

using namespace tegu;

namespace {

std::filesystem::path media_folder;
std::filesystem::path reference_file;
std::vector<export_format> formats;

// A sine of a different pitch on each channel, made as the export asks for it
class sine_source final : public pcm_source {
public:
	sine_source(int rate, int channels, double seconds) : m_rate(rate), m_channels(channels), m_frames(size_t(seconds * rate)) {}

	format pcm_format() const override { return {m_rate, m_channels, usual_layout(m_channels)}; }
	double duration() const override { return double(m_frames) / m_rate; }
	const export_metadata& metadata() const override { return m_metadata; }
	std::string error() const override { return {}; }

	bool read(float* out, size_t frames, size_t& read) override {
		read = std::min(frames, m_frames - m_position);
		for (size_t i = 0; i < read; i++) {
			for (int c = 0; c < m_channels; c++)
				*out++ = sample(m_position + i, c);
		}
		m_position += read;
		return true;
	}

	static float sample(size_t position, int channel) {
		return 0.5f * float(std::sin(2 * std::numbers::pi * (440.0 + 110.0 * channel) * double(position) / 44100));
	}

	export_metadata m_metadata;

private:
	int m_rate;
	int m_channels;
	size_t m_frames;
	size_t m_position = 0;
};

const export_format& format(std::string_view id) {
	return test::format_of(formats, id);
}

std::optional<test::decoded_audio> decode(const std::filesystem::path& path) {
	std::string error;
	std::optional<test::decoded_audio> result = test::decode_with_ffmpeg_plugin(path, error);
	CHECK(result.has_value());
	if (!result)
		std::fprintf(stderr, "%ls: %s\n", path.c_str(), error.c_str());
	return result;
}

std::unique_ptr<pcm_source> open_file(const std::filesystem::path& path) {
	std::string error;
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	if (plugins.empty())
		return nullptr;
	return plugin_pcm_source::open(test::executable_path(), plugins.front(), {}, path.wstring(), 0, -1, error);
}

export_result run_export(pcm_source& source, const export_format& f, size_t quality, const std::filesystem::path& path, int rate = 0, const speaker_layout& speakers = {}, const mix_options& mix = {}) {
	export_progress progress;
	return export_audio(source, {f, quality, rate, speakers, mix}, path, progress);
}

float peak(const std::vector<float>& samples) {
	float result = 0;
	for (float s : samples)
		result = std::max(result, std::fabs(s));
	return result;
}

std::optional<std::string> tag_of(const export_metadata& metadata, std::string_view key) {
	for (const auto& [name, value] : metadata.tags) {
		if (std::equal(name.begin(), name.end(), key.begin(), key.end(), [](char a, char b) { return std::tolower(a) == std::tolower(b); }))
			return value;
	}
	return std::nullopt;
}

// Every quality of every format makes a file that plays the length of the audio, in a rate the
// format takes
void every_format_and_quality_makes_a_file_of_the_same_length() {
	test::temporary_folder folder;
	CHECK(formats.size() == 9);
	for (const export_format& f : formats) {
		std::vector<int> rates = export_sample_rates(f.format);
		CHECK(!rates.empty());
		for (size_t q = 0; q < f.format.qualities.size(); q++) {
			sine_source source(44100, 2, 2);
			std::filesystem::path path = folder.path / (L"out" + std::to_wstring(q) + file_extension(f.format));
			export_result result = run_export(source, f, q, path);
			CHECK(result.status == export_status::done);
			if (result.status != export_status::done) {
				std::fprintf(stderr, "%s quality %zu: %s\n", f.format.id.c_str(), q, result.error.c_str());
				continue;
			}
			std::optional<test::decoded_audio> back = decode(path);
			if (!back)
				continue;
			CHECK(back->format.channels == 2);
			CHECK(std::find(rates.begin(), rates.end(), back->format.sample_rate) != rates.end());
			double seconds = double(back->samples.size() / 2) / back->format.sample_rate;
			CHECK(std::fabs(seconds - 2) < 0.1);
			CHECK(peak(back->samples) > 0.2f);
		}
	}
}

// What a lossless format wrote reads back to within the step of its depth
void lossless_formats_keep_the_samples() {
	struct lossless {
		const char* format;
		size_t quality;
		float tolerance;
	};
	const lossless cases[] = {
		{"wav", 0, 1.0f / 32768},
		{"wav", 1, 1e-6f},
		{"wav", 2, 1e-7f},
		{"aiff", 1, 1e-6f},
		{"flac", 0, 1.0f / 32768},
		{"flac", 1, 1e-6f},
		{"alac", 0, 1.0f / 32768},
		{"alac", 1, 1e-6f},
		{"wavpack", 0, 1.0f / 32768},
		{"wavpack", 2, 1e-7f},
	};
	test::temporary_folder folder;
	for (const lossless& c : cases) {
		sine_source source(44100, 2, 1);
		std::filesystem::path path = folder.path / (L"lossless" + file_extension(format(c.format).format));
		CHECK(run_export(source, format(c.format), c.quality, path).status == export_status::done);
		std::optional<test::decoded_audio> back = decode(path);
		if (!back)
			continue;
		CHECK(back->format.sample_rate == 44100 && back->samples.size() == 44100 * 2);
		float worst = 0;
		for (size_t i = 0; i < back->samples.size() && i < 44100 * 2; i++)
			worst = std::max(worst, std::fabs(back->samples[i] - sine_source::sample(i / 2, int(i % 2))));
		CHECK(worst <= c.tolerance);
		if (worst > c.tolerance)
			std::fprintf(stderr, "%s quality %zu: off by %g\n", c.format, c.quality, double(worst));
	}
}

void the_rate_and_the_channels_can_be_chosen() {
	test::temporary_folder folder;
	sine_source source(44100, 2, 1);
	std::filesystem::path path = folder.path / L"chosen.wav";
	CHECK(run_export(source, format("wav"), 0, path, 22050, usual_layout(1)).status == export_status::done);
	std::optional<test::decoded_audio> back = decode(path);
	if (!back)
		return;
	CHECK(back->format.sample_rate == 22050 && back->format.channels == 1);
	CHECK(back->samples.size() == 22050);
}

// Stereo exported to more speakers keeps its two channels on the front pair, and the speakers it has
// no channel for stay silent
void a_layout_with_more_speakers_than_the_source_has_can_be_chosen() {
	test::temporary_folder folder;
	sine_source source(44100, 2, 1);
	std::filesystem::path path = folder.path / L"side.flac";
	speaker_layout side = layout_of_name("5.1(side)");
	CHECK(run_export(source, format("flac"), 1, path, 0, side).status == export_status::done);
	std::optional<test::decoded_audio> back = decode(path);
	if (!back)
		return;
	CHECK(back->format.speakers == side);
	float front = 0, others = 0;
	for (size_t i = 0; i < back->samples.size(); i++) {
		float& peak_of = i % 6 < 2 ? front : others;
		peak_of = std::max(peak_of, std::fabs(back->samples[i]));
	}
	CHECK(front > 0.4f && others == 0);
}

// With the copy upmix, stereo exported to 5.1(side) plays on the center and the side speakers too,
// and the LFE stays silent
void an_upmix_fills_the_speakers_the_source_lacks() {
	test::temporary_folder folder;
	sine_source source(44100, 2, 1);
	std::filesystem::path path = folder.path / L"upmixed.flac";
	speaker_layout side = layout_of_name("5.1(side)");
	mix_options copy;
	copy.upmix = upmix_mode::copy;
	CHECK(run_export(source, format("flac"), 1, path, 0, side, copy).status == export_status::done);
	std::optional<test::decoded_audio> back = decode(path);
	if (!back)
		return;
	CHECK(back->format.speakers == side);
	float peaks[6] = {};
	for (size_t i = 0; i < back->samples.size(); i++)
		peaks[i % 6] = std::max(peaks[i % 6], std::fabs(back->samples[i]));
	CHECK(peaks[2] > 0.2f && peaks[4] > 0.2f && peaks[5] > 0.2f);
	CHECK(peaks[3] == 0);
}

// Opus takes only some rates, and the nearest one is used
void a_rate_the_encoder_lacks_goes_to_the_nearest() {
	test::temporary_folder folder;
	sine_source source(44100, 2, 1);
	std::filesystem::path path = folder.path / L"opus.opus";
	CHECK(run_export(source, format("opus"), 3, path).status == export_status::done);
	std::optional<test::decoded_audio> back = decode(path);
	CHECK(back && back->format.sample_rate == 48000);
}

// MP3 takes at most two channels, so more go down to stereo
void more_channels_than_the_encoder_takes_go_down_to_stereo() {
	test::temporary_folder folder;
	sine_source source(44100, 6, 1);
	std::filesystem::path path = folder.path / L"six.mp3";
	CHECK(format("mp3").format.max_channels == 2);
	CHECK(run_export(source, format("mp3"), 1, path).status == export_status::done);
	std::optional<test::decoded_audio> back = decode(path);
	CHECK(back && back->format.channels == 2);
}

// tagged.m4a has tags and a 96 by 64 PNG cover
void tags_and_cover_art_stay_where_the_format_holds_them() {
	test::temporary_folder folder;
	for (const export_format& f : formats) {
		std::unique_ptr<pcm_source> source = open_file(media_folder / L"tagged.m4a");
		CHECK(source != nullptr);
		if (!source)
			return;
		CHECK(tag_of(source->metadata(), "title") == "A Title" && source->metadata().cover.has_value());
		std::filesystem::path path = folder.path / (L"tagged" + file_extension(f.format));
		CHECK(run_export(*source, f, f.format.default_quality, path).status == export_status::done);
		std::optional<test::decoded_audio> back = decode(path);
		if (!back)
			continue;
		bool has_title = tag_of(back->metadata, "title") == "A Title" && tag_of(back->metadata, "artist") == "An Artist";
		bool has_cover = back->metadata.cover && back->metadata.cover->width == 96 && back->metadata.cover->height == 64;
		CHECK(has_title == f.format.holds_tags);
		CHECK(has_cover == f.format.holds_cover);
		if (has_title != f.format.holds_tags || has_cover != f.format.holds_cover)
			std::fprintf(stderr, "%s: tags %d (expected %d), cover %d (expected %d)\n", f.format.id.c_str(), has_title, f.format.holds_tags, has_cover, f.format.holds_cover);
	}
}

// tagged.m4a has the tags of an MP4 file's brand, which the export leaves out
void tags_the_source_made_for_the_encoding_are_left_out() {
	test::temporary_folder folder;
	std::unique_ptr<pcm_source> source = open_file(media_folder / L"tagged.m4a");
	CHECK(source != nullptr);
	if (!source)
		return;
	CHECK(tag_of(source->metadata(), "major_brand").has_value());
	std::filesystem::path path = folder.path / L"tagged.flac";
	CHECK(run_export(*source, format("flac"), 0, path).status == export_status::done);
	std::optional<test::decoded_audio> back = decode(path);
	if (!back)
		return;
	CHECK(!tag_of(back->metadata, "major_brand") && !tag_of(back->metadata, "compatible_brands") && !tag_of(back->metadata, "minor_version"));
	CHECK(tag_of(back->metadata, "album") == "An Album" && tag_of(back->metadata, "track") == "3/12");
}

void a_canceled_export_leaves_no_file_and_keeps_an_earlier_one() {
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"canceled.wav";
	test::write_text(path, "earlier");

	sine_source source(44100, 2, 1);
	export_progress progress;
	progress.cancel = true;
	CHECK(export_audio(source, {format("wav")}, path, progress).status == export_status::canceled);
	CHECK(test::read_text(path) == "earlier");
	std::filesystem::path fresh = folder.path / L"fresh.wav";
	export_progress again;
	again.cancel = true;
	CHECK(export_audio(source, {format("wav")}, fresh, again).status == export_status::canceled);

	// Nothing else is in the folder
	CHECK(std::distance(std::filesystem::directory_iterator(folder.path), std::filesystem::directory_iterator()) == 1);
}

void a_finished_export_replaces_an_earlier_file_and_reports_all_done() {
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"replaced.wav";
	test::write_text(path, "earlier");
	sine_source source(44100, 1, 0.5);
	export_progress progress;
	CHECK(export_audio(source, {format("wav")}, path, progress).status == export_status::done);
	CHECK(progress.fraction == 1);
	CHECK(std::filesystem::file_size(path) > 40000);
}

// A path the encoder can't write to fails with a reason, and nothing is left behind
void a_path_that_cant_be_written_fails() {
	test::temporary_folder folder;
	sine_source source(44100, 1, 0.5);
	export_result result = run_export(source, format("wav"), 0, folder.path / L"missing" / L"out.wav");
	CHECK(result.status == export_status::failed && !result.error.empty());
}

void a_file_without_audio_cant_be_opened() {
	CHECK(!open_file(media_folder / L"missing.mp3"));
}

// short.mkv has audio and video, and the source takes the audio
void audio_of_a_file_with_video_is_decoded() {
	std::optional<test::decoded_audio> audio = decode(media_folder / L"short.mkv");
	CHECK(audio && audio->format.sample_rate > 0 && audio->format.channels > 0 && !audio->samples.empty());
}

// Audio already decoded, as a source to export
class memory_source final : public pcm_source {
public:
	memory_source(format f, std::vector<float> samples, export_metadata metadata) : m_format(std::move(f)), m_samples(std::move(samples)), m_metadata(std::move(metadata)) {}

	format pcm_format() const override { return m_format; }
	double duration() const override { return double(m_samples.size() / size_t(m_format.channels)) / m_format.sample_rate; }
	const export_metadata& metadata() const override { return m_metadata; }
	std::string error() const override { return {}; }

	bool read(float* out, size_t frames, size_t& read) override {
		read = std::min(frames, (m_samples.size() - m_position) / size_t(m_format.channels));
		std::copy_n(m_samples.data() + m_position, read * size_t(m_format.channels), out);
		m_position += read * size_t(m_format.channels);
		return true;
	}

private:
	format m_format;
	std::vector<float> m_samples;
	export_metadata m_metadata;
	size_t m_position = 0;
};

// The root mean square of the difference of the samples both have
double rms_difference(const std::vector<float>& a, const std::vector<float>& b) {
	size_t count = std::min(a.size(), b.size());
	double sum = 0;
	for (size_t i = 0; i < count; i++)
		sum += double(a[i] - b[i]) * double(a[i] - b[i]);
	return count > 0 ? std::sqrt(sum / double(count)) : 0;
}

// Whether the export decodes as the reference entry says
bool same_as_reference(const nlohmann::json& entry, const test::decoded_audio& back) {
	std::string title;
	if (std::optional<std::string> t = tag_of(back.metadata, "title"))
		title = *t;
	return std::to_string(test::sample_digest(back.samples)) == entry["hash"].get<std::string>() && back.samples.size() == entry["samples"].get<size_t>() &&
		back.format.sample_rate == entry["sample_rate"].get<int>() && back.format.channels == entry["channels"].get<int>() && title == entry["title"].get<std::string>();
}

// Each test file exports to each format at its default quality as it did when the player encoded with
// FFmpeg itself, decoding to the same samples, with its title.
//
// The export resampled with swresample then, and resamples with the player's own resampler now. Where
// the format lacks the file's rate, the audio resampled with swresample still exports to the same
// samples, and the export of the file differs from that by less than the encoder's own error.
void each_test_file_exports_as_before() {
	std::ifstream file(reference_file);
	nlohmann::json reference = nlohmann::json::parse(file, nullptr, false);
	CHECK(reference.is_array() && reference.size() == 99);
	if (!reference.is_array())
		return;
	test::temporary_folder folder;
	for (const nlohmann::json& entry : reference) {
		std::string name = entry["file"], id = entry["format"];
		const export_format& f = format(id);
		std::unique_ptr<pcm_source> source = open_file(media_folder / name);
		CHECK(source != nullptr);
		if (!source)
			continue;
		const pcm_source::format in = source->pcm_format();
		int out_rate = export_sample_rate(f.format, 0, in.sample_rate);
		std::filesystem::path path = folder.path / (std::filesystem::path(name).stem().wstring() + file_extension(f.format));
		export_result result = run_export(*source, f, f.format.default_quality, path);
		CHECK(result.status == export_status::done);
		std::optional<test::decoded_audio> back = result.status == export_status::done ? decode(path) : std::nullopt;
		if (!back)
			continue;
		if (out_rate == in.sample_rate) {
			bool same = same_as_reference(entry, *back);
			CHECK(same);
			if (!same)
				std::fprintf(stderr, "  %s to %s differs from before\n", name.c_str(), id.c_str());
			continue;
		}

		// As the export resampled before
		std::optional<test::decoded_audio> original = decode(media_folder / name);
		if (!original)
			continue;
		std::vector<float> resampled = test::resample_with_ffmpeg(original->samples, in.channels, in.sample_rate, out_rate);
		memory_source swr_source({out_rate, in.channels, in.speakers}, resampled, original->metadata);
		std::filesystem::path swr_path = folder.path / (L"swr" + file_extension(f.format));
		CHECK(run_export(swr_source, f, f.format.default_quality, swr_path).status == export_status::done);
		std::optional<test::decoded_audio> before = decode(swr_path);
		if (!before)
			continue;
		bool same = same_as_reference(entry, *before);
		CHECK(same);
		double encoder_error = rms_difference(before->samples, resampled);
		double difference = rms_difference(back->samples, before->samples);
		bool same_length = back->samples.size() == before->samples.size() && back->format.sample_rate == before->format.sample_rate;
		CHECK(same_length);
		CHECK(difference < encoder_error);
		if (!same || !same_length || difference >= encoder_error)
			std::fprintf(stderr, "  %s to %s: same %d, off by %g where the encoder is off by %g, %zu samples against %zu\n", name.c_str(), id.c_str(), same, difference, encoder_error, back->samples.size(), before->samples.size());
	}
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 3) {
		std::fprintf(stderr, "usage: audio_export_test <tests/media> <tests/media_reference_exports.json>\n");
		return 2;
	}
	media_folder = argv[1];
	reference_file = argv[2];
	// Cover art is decoded with the Windows Imaging Component, a COM API
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return 1;
	formats = test::ffmpeg_export_formats();
	const test::test_case tests[] = {
		{"every_format_and_quality_makes_a_file_of_the_same_length", every_format_and_quality_makes_a_file_of_the_same_length},
		{"lossless_formats_keep_the_samples", lossless_formats_keep_the_samples},
		{"the_rate_and_the_channels_can_be_chosen", the_rate_and_the_channels_can_be_chosen},
		{"a_layout_with_more_speakers_than_the_source_has_can_be_chosen", a_layout_with_more_speakers_than_the_source_has_can_be_chosen},
		{"an_upmix_fills_the_speakers_the_source_lacks", an_upmix_fills_the_speakers_the_source_lacks},
		{"a_rate_the_encoder_lacks_goes_to_the_nearest", a_rate_the_encoder_lacks_goes_to_the_nearest},
		{"more_channels_than_the_encoder_takes_go_down_to_stereo", more_channels_than_the_encoder_takes_go_down_to_stereo},
		{"tags_and_cover_art_stay_where_the_format_holds_them", tags_and_cover_art_stay_where_the_format_holds_them},
		{"tags_the_source_made_for_the_encoding_are_left_out", tags_the_source_made_for_the_encoding_are_left_out},
		{"a_canceled_export_leaves_no_file_and_keeps_an_earlier_one", a_canceled_export_leaves_no_file_and_keeps_an_earlier_one},
		{"a_finished_export_replaces_an_earlier_file_and_reports_all_done", a_finished_export_replaces_an_earlier_file_and_reports_all_done},
		{"a_path_that_cant_be_written_fails", a_path_that_cant_be_written_fails},
		{"a_file_without_audio_cant_be_opened", a_file_without_audio_cant_be_opened},
		{"audio_of_a_file_with_video_is_decoded", audio_of_a_file_with_video_is_decoded},
		{"each_test_file_exports_as_before", each_test_file_exports_as_before},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
