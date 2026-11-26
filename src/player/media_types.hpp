#pragma once

#include <span>
#include <string_view>

namespace tegu {

// The file types the player opens with FFmpeg and as playlists, by extension in lowercase without
// the dot, as file_extension() gives them. res/media_types.json lists them, and
// tools/register_file_types.ps1 registers the same types with Windows.
std::span<const std::string_view> audio_extensions();
std::span<const std::string_view> video_extensions();
std::span<const std::string_view> playlist_extensions();

// Whether the extension is one of the audio or video types
bool is_media_extension(std::string_view extension);

}
