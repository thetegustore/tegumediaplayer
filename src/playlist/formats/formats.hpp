#pragma once

#include "playlist/playlist_file.hpp"

namespace tegu {

// The playlist formats, each defined in a file of its own, which playlist_formats() lists

// XSPF, the XML Shareable Playlist Format, version 1
extern const playlist_format xspf_format;

// M3U in UTF-8, with or without the #EXTM3U header
extern const playlist_format m3u8_format;

// M3U in UTF-8 or in the system's code page, which reading tells apart
extern const playlist_format m3u_format;

}
