#include "ffmpeg/codec.hpp"

namespace tegu::ffmpeg_plugin {

namespace {

// The GPU format whenever FFmpeg offers it. FFmpeg offers only software formats when the GPU can't
// decode the stream, and then the context's opaque pointer turns null.
AVPixelFormat pick_gpu_format(AVCodecContext* ctx, const AVPixelFormat* formats) {
	for (const AVPixelFormat* f = formats; *f != AV_PIX_FMT_NONE; f++) {
		if (*f == AV_PIX_FMT_D3D11)
			return *f;
	}
	ctx->opaque = nullptr;
	return avcodec_default_get_format(ctx, formats);
}

// What opaque points at while the GPU decodes
int gpu_mark = 0;

}

bool has_range_compression(AVCodecID codec) {
	return codec == AV_CODEC_ID_AC3 || codec == AV_CODEC_ID_EAC3;
}

av::codec_context_ptr open_codec(const AVStream* stream, ID3D11Device* device, int held_frames, bool compress, std::string& error) {
	const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
	if (!codec) {
		error = std::string("FFmpeg has no ") + avcodec_get_name(stream->codecpar->codec_id) + " decoder";
		return nullptr;
	}

	av::codec_context_ptr ctx(avcodec_alloc_context3(codec));
	if (!ctx || avcodec_parameters_to_context(ctx.get(), stream->codecpar) < 0) {
		error = "the stream's codec parameters can't be read";
		return nullptr;
	}
	ctx->pkt_timebase = stream->time_base;
	ctx->thread_count = 0;

	if (device && codec->type == AVMEDIA_TYPE_VIDEO) {
		bool supported = false;
		for (int i = 0; const AVCodecHWConfig* config = avcodec_get_hw_config(codec, i); i++) {
			if (config->device_type == AV_HWDEVICE_TYPE_D3D11VA && (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
				supported = true;
		}
		if (supported) {
			if (av::buffer_ref_ptr hw = av::d3d11_device_context(device)) {
				ctx->hw_device_ctx = hw.release();
				ctx->extra_hw_frames = held_frames;
				ctx->get_format = pick_gpu_format;
				ctx->opaque = &gpu_mark;
				// The GPU decodes one frame at a time. Frame threads would only add a frame of delay
				// and a decoder surface each.
				ctx->thread_count = 1;
			}
		}
	}

	// FFmpeg's AC-3 decoders scale the stream's compression by drc_scale, from 0 for none to 1 for
	// all of it
	if (has_range_compression(codec->id))
		av_opt_set_double(ctx->priv_data, "drc_scale", compress ? 1.0 : 0.0, 0);

	if (int ret = avcodec_open2(ctx.get(), codec, nullptr); ret < 0) {
		error = std::string("the ") + codec->name + " decoder can't open: " + av::error_string(ret);
		return nullptr;
	}
	return ctx;
}

bool decoded_on_gpu(const AVCodecContext* context) {
	return context->hw_device_ctx && context->opaque == &gpu_mark;
}

}
