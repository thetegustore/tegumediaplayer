#pragma once

#include "util/pixel_image.hpp"

#include <cstdint>

namespace tegu {

// PNG files go through the Windows Imaging Component, so the calling thread must have COM
// initialized.

// Writes 32-bit BGRA pixels to a PNG file. Returns false when the file can't be written.
bool write_png(const wchar_t* path, const uint8_t* bgra, uint32_t width, uint32_t height, uint32_t pitch);

// Reads a PNG file, or another picture file decode_picture() reads. Returns an empty picture when the
// file can't be read.
pixel_image read_png(const wchar_t* path);

}
