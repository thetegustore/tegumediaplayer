// Writing and reading PNG files

#include "util/png_file.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <objbase.h>

using namespace tegu;

namespace {

void reads_back_what_it_wrote() {
	test::temporary_folder folder;
	std::wstring path = (folder.path / L"image.png").wstring();
	const uint32_t pixels[] = {0xff0000ff, 0xff00ff00, 0x80ff0000, 0x00000000, 0xffffffff, 0xff102030};
	CHECK(write_png(path.c_str(), reinterpret_cast<const uint8_t*>(pixels), 3, 2, 3 * 4));

	pixel_image image = read_png(path.c_str());
	CHECK(image.width == 3 && image.height == 2);
	CHECK(image.pixels == std::vector<uint32_t>(std::begin(pixels), std::end(pixels)));
}

void a_missing_file_reads_as_empty() {
	test::temporary_folder folder;
	CHECK(read_png((folder.path / L"missing.png").c_str()).empty());
}

void a_file_that_isnt_a_png_reads_as_empty() {
	test::temporary_folder folder;
	std::filesystem::path path = folder.path / L"text.png";
	test::write_text(path, "not a picture");
	CHECK(read_png(path.c_str()).empty());
}

}

int main() {
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"reads_back_what_it_wrote", reads_back_what_it_wrote},
		{"a_missing_file_reads_as_empty", a_missing_file_reads_as_empty},
		{"a_file_that_isnt_a_png_reads_as_empty", a_file_that_isnt_a_png_reads_as_empty},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
