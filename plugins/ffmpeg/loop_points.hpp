#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>

namespace tegu::ffmpeg_plugin {

// Where the loop of a file's audio starts and ends, in samples of the audio from its start. The end
// is the first sample after the loop.
struct loop_points {
	int64_t start = 0;
	int64_t end = 0;
};

// The loop the file declares for its audio stream, or nothing. It comes from LOOPSTART with
// LOOPLENGTH or LOOPEND tags, as in Vorbis comments, else from the first loop of a WAV file's smpl
// chunk, else from an ADX header, as the header layout in Wikipedia's ADX article gives it.
std::optional<loop_points> find_loop_points(const AVFormatContext* ic, const AVStream* audio, const std::filesystem::path& path);

}
