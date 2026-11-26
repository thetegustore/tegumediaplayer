// Decoding the bytes of picture files, such as cover art a plugin gives

#include "util/picture_bytes.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstring>
#include <vector>

using namespace tegu;

namespace {

// A BMP file of the size in one color, given as 0xAARRGGBB
std::vector<uint8_t> bmp(int width, int height, uint32_t color) {
	BITMAPFILEHEADER file = {};
	BITMAPINFOHEADER info = {sizeof(info), width, height, 1, 32, BI_RGB};
	file.bfType = 0x4d42; // "BM"
	file.bfOffBits = sizeof(file) + sizeof(info);
	file.bfSize = file.bfOffBits + DWORD(width * height * 4);
	std::vector<uint8_t> bytes(file.bfSize);
	std::memcpy(bytes.data(), &file, sizeof(file));
	std::memcpy(bytes.data() + sizeof(file), &info, sizeof(info));
	for (size_t i = file.bfOffBits; i < bytes.size(); i += 4)
		std::memcpy(bytes.data() + i, &color, 4);
	return bytes;
}

void decodes_a_picture_that_fits_as_it_is() {
	pixel_image image = decode_picture(bmp(3, 2, 0xff00ff00), 512);
	CHECK(image.width == 3 && image.height == 2);
	CHECK(image.pixels == std::vector<uint32_t>(6, 0xff00ff00));
}

void scales_a_large_picture_down_to_fit() {
	pixel_image image = decode_picture(bmp(400, 100, 0xff0000ff), 200);
	CHECK(image.width == 200 && image.height == 50);
	CHECK(!image.empty() && image.pixels[image.pixels.size() / 2] == 0xff0000ff);
}

void bytes_that_are_no_picture_decode_to_nothing() {
	std::vector<uint8_t> text = {'n', 'o', 't', ' ', 'a', ' ', 'p', 'i', 'c', 't', 'u', 'r', 'e'};
	CHECK(decode_picture(text, 512).empty());
	CHECK(decode_picture({}, 512).empty());
}

}

int main() {
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"decodes_a_picture_that_fits_as_it_is", decodes_a_picture_that_fits_as_it_is},
		{"scales_a_large_picture_down_to_fit", scales_a_large_picture_down_to_fit},
		{"bytes_that_are_no_picture_decode_to_nothing", bytes_that_are_no_picture_decode_to_nothing},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
