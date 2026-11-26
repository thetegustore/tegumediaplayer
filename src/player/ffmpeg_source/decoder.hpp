#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "player/ffmpeg_source/packet_queue.hpp"

#include <string>

struct ID3D11Device;

namespace tegu {

// A codec context fed from a packet queue. A packet from a new serial flushes the codec first, and
// a restart packet drains it and starts it over within the serial.
class decoder {
public:
	enum class result { frame, end, aborted };

	decoder(av::codec_context_ptr context, packet_queue& queue);

	decoder(const decoder&) = delete;
	decoder& operator=(const decoder&) = delete;

	// Decodes the next frame. Returns end once for each serial whose stream ended.
	result decode(AVFrame* frame);

	AVCodecContext* context() const { return m_context.get(); }

	// Whether FFmpeg fell back to software decoding although the codec was opened for the GPU,
	// because the GPU can't decode this stream
	bool fell_back_to_software() const { return m_software_fallback; }

	// Replaces the codec context, such as with one opened for software decoding
	void replace_context(av::codec_context_ptr context);

	// Serial of the packets the last frame or end came from.
	int serial() const { return m_serial; }

private:
	av::codec_context_ptr m_context;
	packet_queue& m_queue;
	av::packet_ptr m_packet;
	bool m_packet_pending = false;
	bool m_restarting = false; // draining for a restart packet
	bool m_software_fallback = false; // set by the codec's get_format through its opaque pointer
	int m_serial = -1;
};

// Opens a decoder for the stream. With a device, video decodes on the GPU through D3D11VA when the
// codec and profile allow it, and in software otherwise. Returns nullptr and sets error on failure.
av::codec_context_ptr open_codec(AVStream* stream, ID3D11Device* device, int extra_frames, std::string& error);

}
