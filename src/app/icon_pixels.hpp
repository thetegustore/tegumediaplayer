#pragma once

#include "util/pixel_image.hpp"

#include <windows.h>

namespace tegu {

// The pixels of a square icon at the icon's own size. Empty when the icon can't be read.
pixel_image icon_pixels(HICON icon);

}
