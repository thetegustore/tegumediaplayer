#include "export/export_format.hpp"

#include "export/formats/formats.hpp"
#include "ffmpeg/ffmpeg.hpp"

#include <algorithm>
#include <iterator>

namespace tegu {

namespace {

constexpr int usual_sample_rates[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000, 176400, 192000};

// What the format's encoder takes for the default quality, or null when FFmpeg lacks it
const AVCodec* default_encoder(const export_format& format) {
	const export_format_info& info = format.info();
	return avcodec_find_encoder_by_name(format.setup(info.qualities[info.default_quality]).encoder.c_str());
}

}

std::span<const export_format* const> export_formats() {
	static const export_format* const formats[] = {
		&wav_export_format(),
		&aiff_export_format(),
		&flac_export_format(),
		&alac_export_format(),
		&wavpack_export_format(),
		&mp3_export_format(),
		&vorbis_export_format(),
		&opus_export_format(),
		&aac_export_format(),
	};
	return formats;
}

const export_format* find_export_format(std::string_view id) {
	for (const export_format* format : export_formats()) {
		if (format->info().id == id)
			return format;
	}
	return nullptr;
}

std::vector<int> export_sample_rates(const export_format& format) {
	std::vector<int> rates(std::begin(usual_sample_rates), std::end(usual_sample_rates));
	const AVCodec* codec = default_encoder(format);
	if (!codec)
		return rates;

	// No list means any rate
	const void* supported = nullptr;
	int count = 0;
	if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_SAMPLE_RATE, 0, &supported, &count) < 0 || !supported)
		return rates;
	const int* list = static_cast<const int*>(supported);
	std::erase_if(rates, [&](int rate) { return std::find(list, list + count, rate) == list + count; });
	return rates;
}

int export_max_channels(const export_format& format) {
	constexpr int any = 8;
	const AVCodec* codec = default_encoder(format);
	if (!codec)
		return any;
	const void* supported = nullptr;
	int count = 0;
	if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_CHANNEL_LAYOUT, 0, &supported, &count) < 0 || !supported)
		return any;
	const auto* layouts = static_cast<const AVChannelLayout*>(supported);
	int most = 1;
	for (int i = 0; i < count; i++)
		most = std::max(most, layouts[i].nb_channels);
	return most;
}

}
