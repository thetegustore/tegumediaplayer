#pragma once

#include "player/media_info.hpp"

namespace tegu {

// Gives a file without cover art of its own the picture its folder keeps for it, such as Folder.jpg,
// scaled to fit cover_size. Files that aren't on disk, and folders without such a picture, keep no
// cover. The Windows Imaging Component reads the picture, so the calling thread must have COM
// initialized.
void add_folder_cover(media_info& info);

}
