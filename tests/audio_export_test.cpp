// Exporting audio to each format: the length, rate and channels that come out, the samples of the
// lossless formats, and the tags and cover art that stay
//
//   audio_export_test <tests/media>

#include "export/audio_export.hpp"
#include "export/ffmpeg_pcm_source.hpp"
#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace tegu;

namespace {

std::filesystem::path media_folder;

// A sine of a different pitch on each channel, made as the export asks for it
class sine_source final : public pcm_source {
public:
	sine_source(int rate, int channels, double seconds) : m_rate(rate), m_channels(channels), m_frames(size_t(seconds * rate)) {}

	format pcm_format() const override { return {m_rate, m_channels, 0}; }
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

struct decoded {
	pcm_source::format format;
	std::vector<float> samples;
	export_metadata metadata;
};

std::optional<decoded> decode(const std::filesystem::path& path) {
	std::string error;
	std::unique_ptr<ffmpeg_pcm_source> source = ffmpeg_pcm_source::open(path, -1, error);
	CHECK(source != nullptr);
	if (!source) {
		std::fprintf(stderr, "%ls: %s\n", path.c_str(), error.c_str());
		return std::nullopt;
	}
	decoded result{source->pcm_format(), {}, source->metadata()};
	std::vector<float> chunk(1000 * size_t(result.format.channels));
	for (size_t read = 1; read > 0;) {
		CHECK(source->read(chunk.data(), 1000, read));
		result.samples.insert(result.samples.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(read) * result.format.channels);
	}
	return result;
}

export_result run_export(pcm_source& source, const export_format& format, size_t quality, const std::filesystem::path& path, int rate = 0, int channels = 0) {
	export_progress progress;
	return export_audio(source, {&format, quality, rate, channels}, path, progress);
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

// Every quality of every format makes a file that plays the length of the audio, in the rate the
// encoder takes
void every_format_and_quality_makes_a_file_of_the_same_length() {
	test::temporary_folder folder;
	for (const export_format* format : export_formats()) {
		const export_format_info& info = format->info();
		std::vector<int> rates = export_sample_rates(*format);
		CHECK(!rates.empty());
		for (size_t q = 0; q < info.qualities.size(); q++) {
			sine_source source(44100, 2, 2);
			std::filesystem::path path = folder.path / (std::wstring(L"out") + std::to_wstring(q) + L"." + std::wstring(info.extension));
			export_result result = run_export(source, *format, q, path);
			CHECK(result.status == export_status::done);
			if (result.status != export_status::done) {
				std::fprintf(stderr, "%.*s quality %zu: %s\n", int(info.id.size()), info.id.data(), q, result.error.c_str());
				continue;
			}
			std::optional<decoded> back = decode(path);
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
		const export_format& format;
		size_t quality;
		float tolerance;
	};
	const lossless cases[] = {
		{*find_export_format("wav"), 0, 1.0f / 32768},
		{*find_export_format("wav"), 1, 1e-6f},
		{*find_export_format("wav"), 2, 1e-7f},
		{*find_export_format("aiff"), 1, 1e-6f},
		{*find_export_format("flac"), 0, 1.0f / 32768},
		{*find_export_format("flac"), 1, 1e-6f},
		{*find_export_format("alac"), 0, 1.0f / 32768},
		{*find_export_format("alac"), 1, 1e-6f},
		{*find_export_format("wavpack"), 0, 1.0f / 32768},
		{*find_export_format("wavpack"), 2, 1e-7f},
	};
	test::temporary_folder folder;
	for (const lossless& c : cases) {
		sine_source source(44100, 2, 1);
		std::filesystem::path path = folder.path / (std::wstring(L"lossless.") + std::wstring(c.format.info().extension));
		CHECK(run_export(source, c.format, c.quality, path).status == export_status::done);
		std::optional<decoded> back = decode(path);
		if (!back)
			continue;
		CHECK(back->format.sample_rate == 44100 && back->samples.size() == 44100 * 2);
		float worst = 0;
		for (size_t i = 0; i < back->samples.size() && i < 44100 * 2; i++)
			worst = std::max(worst, std::fabs(back->samples[i] - sine_source::sample(i / 2, int(i % 2))));
		CHECK(worst <= c.tolerance);
		if (worst > c.tolerance)
			std::fprintf(stderr, "%.*s quality %zu: off by %g\n", int(c.format.info().id.size()), c.format.info().id.data(), c.quality, double(worst));
	}
}

void the_rate_and_the_channels_can_be_chosen() {
	test::temporary_folder folder;
	sine_source source(44100, 2, 1);
	std::filesystem::path path = folder.path / L"chosen.wav";
	CHECK(run_export(source, *find_export_format("wav"), 0, path, 22050, 1).status == export_status::done);
	std::optional<decoded> back = decode(path);
	if (!back)
		return;
	CHECK(back->format.sample_rate == 22050 && back->format.channels == 1);
	CHECK(std::abs(int(back->samples.size()) - 22050) < 10);
}

// Opus takes only some rates, and the nearest one is used
void a_rate_the_encoder_lacks_goes_to_the_nearest() {
	test::temporary_folder folder;
	sine_source source(44100, 2, 1);
	std::filesystem::path path = folder.path / L"opus.opus";
	CHECK(run_export(source, *find_export_format("opus"), 3, path).status == export_status::done);
	std::optional<decoded> back = decode(path);
	CHECK(back && back->format.sample_rate == 48000);
}

// MP3 takes at most two channels, so more go down to stereo
void more_channels_than_the_encoder_takes_go_down_to_stereo() {
	test::temporary_folder folder;
	sine_source source(44100, 6, 1);
	std::filesystem::path path = folder.path / L"six.mp3";
	CHECK(export_max_channels(*find_export_format("mp3")) == 2);
	CHECK(run_export(source, *find_export_format("mp3"), 1, path).status == export_status::done);
	std::optional<decoded> back = decode(path);
	CHECK(back && back->format.channels == 2);
}

// tagged.m4a has tags and a 96 by 64 PNG cover
void tags_and_cover_art_stay_where_the_format_holds_them() {
	std::string error;
	test::temporary_folder folder;
	for (const export_format* format : export_formats()) {
		const export_format_info& info = format->info();
		std::unique_ptr<ffmpeg_pcm_source> source = ffmpeg_pcm_source::open(media_folder / L"tagged.m4a", -1, error);
		CHECK(source != nullptr);
		if (!source)
			return;
		CHECK(tag_of(source->metadata(), "title") == "A Title" && source->metadata().cover.has_value());
		std::filesystem::path path = folder.path / (std::wstring(L"tagged.") + std::wstring(info.extension));
		CHECK(run_export(*source, *format, info.default_quality, path).status == export_status::done);
		std::optional<decoded> back = decode(path);
		if (!back)
			continue;
		bool has_title = tag_of(back->metadata, "title") == "A Title" && tag_of(back->metadata, "artist") == "An Artist";
		bool has_cover = back->metadata.cover && back->metadata.cover->width == 96 && back->metadata.cover->height == 64;
		CHECK(has_title == info.holds_tags);
		CHECK(has_cover == info.holds_cover);
		if (has_title != info.holds_tags || has_cover != info.holds_cover)
			std::fprintf(stderr, "%.*s: tags %d (expected %d), cover %d (expected %d)\n", int(info.id.size()), info.id.data(), has_title, info.holds_tags, has_cover, info.holds_cover);
	}
}

void tags_the_source_made_for_the_encoding_are_left_out() {
	std::string error;
	std::unique_ptr<ffmpeg_pcm_source> source = ffmpeg_pcm_source::open(media_folder / L"tagged.m4a", -1, error);
	CHECK(source != nullptr);
	if (source) {
		CHECK(!tag_of(source->metadata(), "major_brand") && !tag_of(source->metadata(), "encoder"));
		CHECK(tag_of(source->metadata(), "album") == "An Album" && tag_of(source->metadata(), "track") == "3/12");
	}
}

void a_canceled_export_leaves_no_file_and_keeps_an_earlier_one() {
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"canceled.wav";
	test::write_text(path, "earlier");

	sine_source source(44100, 2, 1);
	export_progress progress;
	progress.cancel = true;
	CHECK(export_audio(source, {find_export_format("wav"), 0, 0, 0}, path, progress).status == export_status::canceled);
	CHECK(test::read_text(path) == "earlier");
	std::filesystem::path fresh = folder.path / L"fresh.wav";
	export_progress again;
	again.cancel = true;
	CHECK(export_audio(source, {find_export_format("wav"), 0, 0, 0}, fresh, again).status == export_status::canceled);

	// Nothing else is in the folder
	CHECK(std::distance(std::filesystem::directory_iterator(folder.path), std::filesystem::directory_iterator()) == 1);
}

void a_finished_export_replaces_an_earlier_file_and_reports_all_done() {
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"replaced.wav";
	test::write_text(path, "earlier");
	sine_source source(44100, 1, 0.5);
	export_progress progress;
	CHECK(export_audio(source, {find_export_format("wav"), 0, 0, 0}, path, progress).status == export_status::done);
	CHECK(progress.fraction == 1);
	CHECK(std::filesystem::file_size(path) > 40000);
}

// A path the encoder can't write to fails with a reason, and nothing is left behind
void a_path_that_cant_be_written_fails() {
	test::temporary_folder folder;
	sine_source source(44100, 1, 0.5);
	export_result result = run_export(source, *find_export_format("wav"), 0, folder.path / L"missing" / L"out.wav");
	CHECK(result.status == export_status::failed && !result.error.empty());
}

void a_file_without_audio_cant_be_opened() {
	std::string error;
	CHECK(!ffmpeg_pcm_source::open(media_folder / L"missing.mp3", -1, error));
	CHECK(!error.empty());
}

// short.mkv has audio and video, and the source takes the audio
void audio_of_a_file_with_video_is_decoded() {
	std::optional<decoded> audio = decode(media_folder / L"short.mkv");
	CHECK(audio && audio->format.sample_rate > 0 && audio->format.channels > 0 && !audio->samples.empty());
}

}

int main(int argc, char** argv) {
	if (argc < 2) {
		std::fprintf(stderr, "usage: audio_export_test <tests/media>\n");
		return 2;
	}
	media_folder = std::filesystem::path(argv[1]);
	const test::test_case tests[] = {
		{"every_format_and_quality_makes_a_file_of_the_same_length", every_format_and_quality_makes_a_file_of_the_same_length},
		{"lossless_formats_keep_the_samples", lossless_formats_keep_the_samples},
		{"the_rate_and_the_channels_can_be_chosen", the_rate_and_the_channels_can_be_chosen},
		{"a_rate_the_encoder_lacks_goes_to_the_nearest", a_rate_the_encoder_lacks_goes_to_the_nearest},
		{"more_channels_than_the_encoder_takes_go_down_to_stereo", more_channels_than_the_encoder_takes_go_down_to_stereo},
		{"tags_and_cover_art_stay_where_the_format_holds_them", tags_and_cover_art_stay_where_the_format_holds_them},
		{"tags_the_source_made_for_the_encoding_are_left_out", tags_the_source_made_for_the_encoding_are_left_out},
		{"a_canceled_export_leaves_no_file_and_keeps_an_earlier_one", a_canceled_export_leaves_no_file_and_keeps_an_earlier_one},
		{"a_finished_export_replaces_an_earlier_file_and_reports_all_done", a_finished_export_replaces_an_earlier_file_and_reports_all_done},
		{"a_path_that_cant_be_written_fails", a_path_that_cant_be_written_fails},
		{"a_file_without_audio_cant_be_opened", a_file_without_audio_cant_be_opened},
		{"audio_of_a_file_with_video_is_decoded", audio_of_a_file_with_video_is_decoded},
	};
	return test::run_tests(tests);
}
