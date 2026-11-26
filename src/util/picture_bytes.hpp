#pragma once

#include "util/pixel_image.hpp"

#include <cstdint>
#include <span>

namespace tegu {

// The picture that the bytes of a picture file hold, such as a PNG, JPEG, BMP or GIF file, scaled
// down to fit max_size on its longer side. Returns an empty picture for bytes that aren't one. The
// Windows Imaging Component reads it, so the calling thread must have COM initialized.
pixel_image decode_picture(std::span<const uint8_t> bytes, int max_size);

}
