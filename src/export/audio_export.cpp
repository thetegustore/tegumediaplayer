#include "export/audio_export.hpp"

#include "audio/channel_mix.hpp"
#include "audio/resampler.hpp"
#include "export/error_text.hpp"
#include "export/plugin_encoder.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <system_error>
#include <vector>

namespace tegu {

namespace {

// Frames read from the source at a time
constexpr size_t chunk_frames = 4096;

// The speakers the export writes: the ones asked for, or else the source's, or stereo, or mono, for
// a format that takes fewer
speaker_layout export_speakers(const plugin_encoder_format& format, const speaker_layout& asked, const speaker_layout& source) {
	const speaker_layout& want = asked.empty() ? source : asked;
	if (int(want.size()) <= format.max_channels)
		return want;
	return usual_layout(format.max_channels >= 2 ? 2 : 1);
}

// Removes the file under construction unless the export is done
class partial_file {
public:
	explicit partial_file(std::filesystem::path path) : m_path(std::move(path)) {}
	~partial_file() {
		if (!m_done) {
			std::error_code ignored;
			std::filesystem::remove(m_path, ignored);
		}
	}

	partial_file(const partial_file&) = delete;
	partial_file& operator=(const partial_file&) = delete;

	const std::filesystem::path& path() const { return m_path; }
	void keep() { m_done = true; }

private:
	std::filesystem::path m_path;
	bool m_done = false;
};

}

export_result export_audio(pcm_source& source, const export_settings& settings, const std::filesystem::path& path, export_progress& progress) {
	auto fail = [](std::string error) { return export_result{export_status::failed, std::move(error)}; };

	const plugin_encoder_format& format = settings.format.format;
	const pcm_source::format in = source.pcm_format();
	if (in.sample_rate <= 0 || in.channels <= 0 || in.speakers.size() != size_t(in.channels))
		return fail(to_utf8(ui_string(str::audio_export::bad_audio)));

	// The rate and the speakers the encoder gets
	int out_rate = export_sample_rate(format, settings.sample_rate, in.sample_rate);
	speaker_layout out_speakers = export_speakers(format, settings.speakers, in.speakers);
	int out_channels = int(out_speakers.size());
	std::optional<channel_mix> mix;
	if (out_speakers != in.speakers)
		mix.emplace(in.speakers, out_speakers, settings.mix, in.sample_rate);
	std::optional<resampler> resample;
	if (out_rate != in.sample_rate) {
		resample.emplace(resampler_kind::sinc, out_channels, resampler::default_zero_crossings);
		resample->set_rates(in.sample_rate, out_rate);
	}

	// Under another name until it is done, which keeps the extension the encoder may look at. The
	// encoder's process closes the file before the partial file goes.
	std::filesystem::path partial_name = path;
	partial_name.replace_extension(L".part" + path.extension().wstring());
	partial_file partial(partial_name);
	std::string error;
	encode_request request = {std::min(settings.quality, format.qualities.size() - 1), out_rate, out_speakers, partial.path(), source.metadata()};
	std::unique_ptr<plugin_encoder> encoder = plugin_encoder::open(settings.format, request, error);
	if (!encoder)
		return fail(error);

	const double total = source.duration() * in.sample_rate;
	std::vector<float> chunk(chunk_frames * size_t(in.channels));
	std::vector<float> mixed;
	std::vector<float> resampled;
	double frames_read = 0;
	auto give = [&](const float* samples, size_t frames) { return frames == 0 || encoder->write(samples, frames, progress.cancel); };
	auto stopped = [&] {
		bool canceled = progress.cancel;
		std::string reason = encoder->error();
		encoder.reset();
		return canceled ? export_result{export_status::canceled, {}} : fail(reason);
	};

	for (;;) {
		if (progress.cancel)
			return stopped();
		size_t got = 0;
		if (!source.read(chunk.data(), chunk_frames, got)) {
			encoder.reset();
			return fail(source.error());
		}
		if (got == 0)
			break;
		frames_read += double(got);
		progress.fraction = total > 0 ? std::min(1.0, frames_read / total) : double(NAN);

		// To the encoder's channels, then its rate
		const float* samples = chunk.data();
		size_t frames = got;
		if (mix) {
			mixed.resize(got * size_t(out_channels));
			mix->apply(samples, got, mixed.data());
			samples = mixed.data();
		}
		if (resample) {
			resampled.clear();
			resample->process(samples, got, resampled);
			samples = resampled.data();
			frames = resampled.size() / size_t(out_channels);
		}
		if (!give(samples, frames))
			return stopped();
	}
	if (resample) {
		resampled.clear();
		resample->flush(resampled);
		if (!give(resampled.data(), resampled.size() / size_t(out_channels)))
			return stopped();
	}
	if (!encoder->finish(progress.cancel))
		return stopped();
	encoder.reset();

	std::error_code rename_error;
	std::filesystem::rename(partial.path(), path, rename_error);
	if (rename_error)
		return fail(error_text(str::audio_export::cant_replace, rename_error.message()));
	partial.keep();
	progress.fraction = 1;
	return {};
}

}
