#pragma once

#include "ffmpeg/ffmpeg.hpp"

#include <tegu/plugin.h>

#include <span>

namespace tegu::ffmpeg_plugin {

// Tells the player what the file holds, for the media information window: its format and size, its
// tags and chapters, each stream by its index, the names of its audio tracks, which are the audio
// streams, and its cover art
void describe(const tegu::host& host, AVFormatContext* ic, std::span<const int> audio_tracks);

}
