#pragma once

#include "ffmpeg/audio_converter.hpp"
#include "ffmpeg/packet_decoder.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tegu::ffmpeg_plugin {

// A second reader of a file, which decodes its audio from the start up to the loop's start, so the
// file goes on from there at the loop's end without a seek. Decoding from the start, it counts the
// samples exactly, which the timestamps after a seek don't do for every codec.
class loop_start_reader {
public:
	// What the reader hands over once it reached the loop's start: its demuxer and decoder, which go
	// on after the loop's start, and the decoded samples from the loop's start on
	struct parts {
		av::format_context_ptr format;
		AVStream* stream = nullptr;
		std::unique_ptr<packet_decoder> decoder;
		audio_converter converter;
		std::vector<float> first;
	};

	// Reads the stream of the file at the UTF-8 path, converted to the layout and the rate, with the
	// dynamic range compression open_codec turns on with compress
	loop_start_reader(std::string path, int stream_index, int64_t loop_start, const AVChannelLayout& layout, int rate, bool compress);
	~loop_start_reader();

	loop_start_reader(const loop_start_reader&) = delete;
	loop_start_reader& operator=(const loop_start_reader&) = delete;

	// Reads or decodes a little further. Returns false once the reader reached the loop's start or
	// failed.
	bool step();

	bool ready() const { return m_ready; }
	bool failed() const { return m_failed; }

	// The parts, once ready
	parts take() { return std::move(m_parts); }

private:
	bool open();

	std::string m_path;
	int m_stream_index;
	int64_t m_loop_start;
	AVChannelLayout m_layout = {};
	int m_rate;
	bool m_compress;
	parts m_parts;
	av::packet_ptr m_packet{av_packet_alloc()};
	av::frame_ptr m_frame{av_frame_alloc()};
	std::vector<float> m_samples;
	int64_t m_position = 0; // samples decoded so far
	bool m_ready = false;
	bool m_failed = false;
};

}
