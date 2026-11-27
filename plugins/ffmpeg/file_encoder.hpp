#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "ffmpeg/formats/format.hpp"

#include <tegu/plugin.h>

#include <memory>
#include <string>

namespace tegu::ffmpeg_plugin {

// An export the plugin writes: FFmpeg's encoder and muxer for the format, and the samples on their
// way to the encoder's sample format and channel layout. The player gives the samples at the
// format's rate and with no more channels than it takes.
class file_encoder {
public:
	~file_encoder();

	// Opens the file and the encoder. Returns null with the reason in the error.
	static std::unique_ptr<file_encoder> open(const tegu_export& request, std::string& error);

	file_encoder(const file_encoder&) = delete;
	file_encoder& operator=(const file_encoder&) = delete;

	// Encodes the frames, or with none writes what is held and finishes the file. Returns false with
	// the reason in the error.
	bool encode(const float* samples, uint32_t frames, std::string& error);

private:
	file_encoder() = default;

	bool start(const tegu_export& request, std::string& error);

	// A frame, or the end for none, through the encoder into the file
	int write_frame(AVFrame* frame);

	// Whole frames from the FIFO while there are some, and at the end the rest
	bool encode_held(bool end, std::string& error);

	av::output_context_ptr m_output;
	av::codec_context_ptr m_codec;
	AVStream* m_stream = nullptr;
	av::swr_ptr m_swr;
	av::audio_fifo_ptr m_fifo;
	av::frame_ptr m_source_frame;
	av::frame_ptr m_converted;
	av::frame_ptr m_encoder_frame;
	av::packet_ptr m_packet;
	AVChannelLayout m_in_layout = {};
	AVChannelLayout m_out_layout = {};
	int m_frame_size = 0;
	bool m_small_last = false;
	int64_t m_next_pts = 0;
	bool m_finished = false;
};

}
