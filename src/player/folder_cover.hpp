#pragma once

#include "player/media_info.hpp"

namespace tegu {

// Gives a file without cover art of its own a picture kept next to it, scaled to fit cover_size. The
// first of these that exists is the picture: one named like the file, one named like the playlist
// file the file came from, and one a folder keeps for its files, such as Folder.jpg. A picture with
// a name is a PNG, JPEG, GIF or BMP file. Files that aren't on disk, and files without such a
// picture, keep no cover. The Windows Imaging Component reads the picture, so the calling thread
// must have COM initialized.
void add_folder_cover(media_info& info, const std::wstring& playlist = {});

}
