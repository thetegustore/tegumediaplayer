#pragma once

#include "player/media_info.hpp"

struct AVFormatContext;

namespace tegu {

// Describes a file opened with its stream info read. FFmpeg takes the context as non-const to guess
// frame rates, but nothing in it changes.
media_info describe_media(AVFormatContext* ic);

}
