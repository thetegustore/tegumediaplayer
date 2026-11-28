#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <string>

namespace tegu::ffmpeg_plugin {

// Opens a decoder for the stream. With a device, video decodes on the GPU through D3D11VA when the
// codec allows it, with surfaces for the frames the caller holds besides those the codec needs.
// FFmpeg falls back to software when the GPU can't decode the stream, which decoded_on_gpu() then
// tells. AC-3 and E-AC-3 apply the stream's dynamic range compression when compress is set. Returns
// null with the reason on failure.
av::codec_context_ptr open_codec(const AVStream* stream, ID3D11Device* device, int held_frames, bool compress, std::string& error);

// Whether the codec has dynamic range compression that open_codec can turn on
bool has_range_compression(AVCodecID codec);

// Whether a context open_codec opened with a device decodes on the GPU, as far as it has decoded
bool decoded_on_gpu(const AVCodecContext* context);

}
