#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <vector>

namespace tegu::ffmpeg_plugin {

// Converts decoded audio frames to interleaved 32-bit float at one rate and with one channel layout,
// making a new converter when a frame of another format, rate or layout comes
class audio_converter {
public:
	audio_converter() = default;
	~audio_converter();

	audio_converter(audio_converter&& other) noexcept;
	audio_converter& operator=(audio_converter&& other) noexcept;

	// Converts the frame into the samples, and returns the frames it gave
	int convert(const AVFrame* frame, const AVChannelLayout& layout, int rate, std::vector<float>& samples);

	// Forgets what the converter holds, as for a seek
	void reset();

private:
	av::swr_ptr m_swr;
	AVChannelLayout m_layout = {}; // of the frames the converter was made for
	int m_format = -1;
	int m_rate = 0;
};

}
