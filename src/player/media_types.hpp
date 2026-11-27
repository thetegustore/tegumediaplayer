#pragma once

#include <span>
#include <string_view>

namespace tegu {

// The playlist types the player opens, by extension in lowercase without the dot, as
// file_extension() gives them. res/media_types.json lists them with the audio and video types the
// FFmpeg plugin declares, and tools/register_file_types.ps1 registers them all with Windows.
std::span<const std::string_view> playlist_extensions();

}
