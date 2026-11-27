#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <deque>
#include <mutex>

namespace tegu::ffmpeg_plugin {

// A stream's decoder, with the packets the demuxer read for the stream that the decoder hasn't taken
// yet. The demuxer reads the packets of the streams in use in the order the file holds them, so one
// stream's packets wait here while the other stream's decoder asks for more.
//
// One thread may put packets while another decodes them. Flushing and replacing the context belong
// to the decoding thread.
class packet_decoder {
public:
	enum class result { frame, needs_packet, end };

	explicit packet_decoder(av::codec_context_ptr context) : m_context(std::move(context)) {}

	AVCodecContext* context() const { return m_context.get(); }

	// Takes the packet's data
	void put(AVPacket* packet);

	// The decoder gives the frames it holds, then starts over, as for the next pass of a file that
	// repeats. Codecs such as Vorbis blend each packet with the one before, which would blend the
	// file's end into its start.
	void put_restart();

	// The decoder gives the frames it holds, then ends
	void put_end();

	// Drops the waiting packets and what the decoder holds, as for a seek
	void flush();

	// Takes the place of the codec context, which starts without the frames the old one held
	void replace(av::codec_context_ptr context);

	// The next frame. needs_packet when the decoder has given all it can from the packets it has.
	result receive(AVFrame* frame);

	// How many packets and marks wait for the decoder
	size_t waiting() const;

private:
	enum class mark { packet, restart, end };

	struct entry {
		av::packet_ptr packet;
		mark kind = mark::packet;
	};

	// Takes the next waiting entry, or returns false when none waits
	bool take(entry& next);

	av::codec_context_ptr m_context;
	mutable std::mutex m_mutex; // for m_waiting
	std::deque<entry> m_waiting;
	bool m_draining = false;      // the decoder got the end of its input and gives what it holds
	bool m_restarts = false;      // and then starts over
	bool m_ended = false;
};

}
