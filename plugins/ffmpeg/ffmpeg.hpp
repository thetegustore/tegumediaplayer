#pragma once

// FFmpeg headers and owning pointers for FFmpeg objects

// hwcontext_d3d11va.h includes d3d11.h, whose C++ operators can't be declared inside extern "C"
#include <windows.h>
#include <d3d11.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/csp.h>
#include <libavutil/display.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <cmath>
#include <memory>
#include <string>

namespace tegu::av {

// The message for an FFmpeg error code
inline std::string error_string(int error) {
	char text[AV_ERROR_MAX_STRING_SIZE];
	av_strerror(error, text, sizeof(text));
	return text;
}

// Whether the stream is a single picture, such as an audio file's cover art, rather than video
inline bool is_attached_picture(const AVStream* stream) {
	return stream && (stream->disposition & AV_DISPOSITION_ATTACHED_PIC);
}

// Clockwise quarter turns to show the stream upright, from its display matrix as ffplay computes
// them
inline int stream_rotation(const AVStream* st) {
	const AVPacketSideData* sd = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
	if (!sd || sd->size < 9 * sizeof(int32_t))
		return 0;
	double degrees = -av_display_rotation_get(reinterpret_cast<const int32_t*>(sd->data));
	if (std::isnan(degrees))
		return 0;
	return int(std::lround(degrees / 90)) & 3;
}

struct frame_deleter {
	void operator()(AVFrame* p) const { av_frame_free(&p); }
};
struct packet_deleter {
	void operator()(AVPacket* p) const { av_packet_free(&p); }
};
struct codec_context_deleter {
	void operator()(AVCodecContext* p) const { avcodec_free_context(&p); }
};
struct format_context_deleter {
	void operator()(AVFormatContext* p) const { avformat_close_input(&p); }
};
struct swr_deleter {
	void operator()(SwrContext* p) const { swr_free(&p); }
};
struct sws_deleter {
	void operator()(SwsContext* p) const { sws_freeContext(p); }
};
struct buffer_ref_deleter {
	void operator()(AVBufferRef* p) const { av_buffer_unref(&p); }
};
struct audio_fifo_deleter {
	void operator()(AVAudioFifo* p) const { av_audio_fifo_free(p); }
};
// An output context with its file: closes the file, if the muxer opened one, and frees the context
struct output_context_deleter {
	void operator()(AVFormatContext* p) const {
		if (p && p->oformat && !(p->oformat->flags & AVFMT_NOFILE))
			avio_closep(&p->pb);
		avformat_free_context(p);
	}
};

using frame_ptr = std::unique_ptr<AVFrame, frame_deleter>;
using packet_ptr = std::unique_ptr<AVPacket, packet_deleter>;
using codec_context_ptr = std::unique_ptr<AVCodecContext, codec_context_deleter>;
using format_context_ptr = std::unique_ptr<AVFormatContext, format_context_deleter>;
using swr_ptr = std::unique_ptr<SwrContext, swr_deleter>;
using sws_ptr = std::unique_ptr<SwsContext, sws_deleter>;
using buffer_ref_ptr = std::unique_ptr<AVBufferRef, buffer_ref_deleter>;
using audio_fifo_ptr = std::unique_ptr<AVAudioFifo, audio_fifo_deleter>;
using output_context_ptr = std::unique_ptr<AVFormatContext, output_context_deleter>;

// Clearing an allocated frame and telling whether it holds one, as video_seek_skip asks of a frame
// type
struct frame_ops {
	static void clear(frame_ptr& frame) { av_frame_unref(frame.get()); }
	static bool empty(const frame_ptr& frame) { return !frame->buf[0]; }
};

// An AVHWDeviceContext for the Direct3D 11 device, which holds a reference to it, or null when FFmpeg
// can't use the device
inline buffer_ref_ptr d3d11_device_context(ID3D11Device* device) {
	buffer_ref_ptr hw(av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA));
	if (!hw)
		return nullptr;
	auto* hwctx = static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(hw->data)->hwctx);
	hwctx->device = device;
	device->AddRef();
	if (av_hwdevice_ctx_init(hw.get()) < 0)
		return nullptr;
	return hw;
}

}
