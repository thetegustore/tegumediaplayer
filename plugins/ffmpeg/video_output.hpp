#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <tegu/abi.h>

#include <optional>
#include <vector>

namespace tegu::ffmpeg_plugin {

// How the plugin gives the player a stream's decoded frames, in the format it named at open: in
// memory, or on the GPU in the player's texture. Frames that come in another format, such as after
// FFmpeg changed its mind about decoding on the GPU, are converted to it.
class video_output {
public:
	// For frames on the GPU whose pixels are in the format, which is one the player's textures take
	static std::optional<video_output> for_gpu(AVPixelFormat sw_format, int width, int height);

	// For frames in memory in the format, which are converted to one the player reads when the player
	// reads no frames of the format
	static video_output for_memory(AVPixelFormat format, int width, int height);

	const tegu_video_format& format() const { return m_format; }

	// Fills in the out frame's pixels, which stay valid until the next call. For a frame on the GPU,
	// the pixels go into the texture the out frame names. Returns false when the frame can't be
	// converted.
	bool deliver(const AVFrame* frame, tegu_video_frame& out);

private:
	video_output() = default;

	bool convert(const AVFrame* frame);
	bool upload(tegu_video_frame& out);

	tegu_video_format m_format = {};
	AVPixelFormat m_av_format = AV_PIX_FMT_NONE; // FFmpeg's name for the format
	int m_width = 0;
	int m_height = 0;

	av::frame_ptr m_held{av_frame_alloc()}; // what the out frame's planes point into
	av::sws_ptr m_sws;
	int m_sws_from = AV_PIX_FMT_NONE;
	int m_sws_width = 0;
	int m_sws_height = 0;
	std::vector<uint8_t> m_upload; // a software frame's planes, as one block for a GPU texture
};

}
