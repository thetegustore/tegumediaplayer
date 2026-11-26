#include "player/ffmpeg_source/decoder.hpp"

#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <d3d11.h>

namespace tegu {

namespace {

// Picks the GPU format whenever FFmpeg offers it. FFmpeg offers only software formats when the GPU
// can't decode the stream, and the decoder then notes the fallback.
AVPixelFormat pick_gpu_format(AVCodecContext* ctx, const AVPixelFormat* formats) {
	for (const AVPixelFormat* f = formats; *f != AV_PIX_FMT_NONE; f++) {
		if (*f == AV_PIX_FMT_D3D11)
			return *f;
	}
	if (ctx->opaque)
		*static_cast<bool*>(ctx->opaque) = true;
	return avcodec_default_get_format(ctx, formats);
}

}

decoder::decoder(av::codec_context_ptr context, packet_queue& queue)
	: m_context(std::move(context)), m_queue(queue), m_packet(av_packet_alloc()) {
	m_context->opaque = &m_software_fallback;
}

void decoder::replace_context(av::codec_context_ptr context) {
	m_context = std::move(context);
	m_context->opaque = &m_software_fallback;
	m_software_fallback = false;
	m_packet_pending = false;
	m_restarting = false;
	av_packet_unref(m_packet.get());
}

// Follows ffplay's decoder_decode_frame
decoder::result decoder::decode(AVFrame* frame) {
	for (;;) {
		if (m_queue.serial() == m_serial) {
			int ret;
			do {
				ret = avcodec_receive_frame(m_context.get(), frame);
				if (ret >= 0)
					return result::frame;
				if (ret == AVERROR_EOF) {
					avcodec_flush_buffers(m_context.get());
					if (!m_restarting)
						return result::end;
					// Drained for a restart, so the stream goes on
					m_restarting = false;
					break;
				}
			} while (ret != AVERROR(EAGAIN));
		}

		// Next packet of the current serial
		for (;;) {
			if (m_packet_pending) {
				m_packet_pending = false;
			} else {
				int serial;
				if (!m_queue.get(m_packet.get(), serial))
					return result::aborted;
				if (serial != m_serial) {
					avcodec_flush_buffers(m_context.get());
					m_serial = serial;
					m_restarting = false;
				}
			}
			if (m_queue.serial() == m_serial)
				break;
			av_packet_unref(m_packet.get());
		}

		// A restart packet has no data, so sending it drains the codec like an end does
		if (packet_queue::is_restart(m_packet.get()))
			m_restarting = true;
		int ret = avcodec_send_packet(m_context.get(), m_packet.get());
		m_packet_pending = ret == AVERROR(EAGAIN);
		if (!m_packet_pending)
			av_packet_unref(m_packet.get());
	}
}

av::codec_context_ptr open_codec(AVStream* stream, ID3D11Device* device, int extra_frames, std::string& error) {
	const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
	if (!codec) {
		error = to_utf8(format_ui_string(str::ffmpeg_source::no_decoder, from_utf8(avcodec_get_name(stream->codecpar->codec_id))));
		return nullptr;
	}

	av::codec_context_ptr ctx(avcodec_alloc_context3(codec));
	if (avcodec_parameters_to_context(ctx.get(), stream->codecpar) < 0) {
		error = to_utf8(ui_string(str::ffmpeg_source::bad_codec_parameters));
		return nullptr;
	}
	ctx->pkt_timebase = stream->time_base;
	ctx->thread_count = 0;

	// GPU decoding on the renderer's device, when the hardware supports the stream
	if (device && codec->type == AVMEDIA_TYPE_VIDEO) {
		bool supported = false;
		for (int i = 0; const AVCodecHWConfig* config = avcodec_get_hw_config(codec, i); i++) {
			if (config->device_type == AV_HWDEVICE_TYPE_D3D11VA && (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
				supported = true;
		}

		if (supported) {
			if (av::buffer_ref_ptr hw = av::d3d11_device_context(device)) {
				ctx->hw_device_ctx = hw.release();
				ctx->extra_hw_frames = extra_frames;
				ctx->get_format = pick_gpu_format;
				// The GPU decodes one frame at a time. Frame threads would only add a frame of delay
				// and a decoder surface each.
				ctx->thread_count = 1;
			}
		}
	}

	if (int ret = avcodec_open2(ctx.get(), codec, nullptr); ret < 0) {
		error = to_utf8(format_ui_string(str::ffmpeg_source::cant_open_decoder, from_utf8(codec->name), from_utf8(av::error_string(ret))));
		return nullptr;
	}
	return ctx;
}

}
