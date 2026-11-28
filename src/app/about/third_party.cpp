#include "app/about/third_party.hpp"

#include "resource.h"

#include <mysofa.h>
#include <nlohmann/json_fwd.hpp>
#include <pugixml.hpp>
#include <zlib.h>

namespace tegu {

std::vector<third_party_library> third_party_libraries() {
	int mysofa_major = 0, mysofa_minor = 0, mysofa_patch = 0;
	mysofa_getversion(&mysofa_major, &mysofa_minor, &mysofa_patch);
	std::wstring mysofa_version = std::to_wstring(mysofa_major) + L"." + std::to_wstring(mysofa_minor) + L"." + std::to_wstring(mysofa_patch);
	return {
		{L"JSON for Modern C++",
			std::to_wstring(NLOHMANN_JSON_VERSION_MAJOR) + L"." + std::to_wstring(NLOHMANN_JSON_VERSION_MINOR) + L"." + std::to_wstring(NLOHMANN_JSON_VERSION_PATCH),
			L"MIT License", IDR_LICENSE_NLOHMANN_JSON},
		// PUGIXML_VERSION holds the major version times 1000 plus the minor version times 10
		{L"pugixml", std::to_wstring(PUGIXML_VERSION / 1000) + L"." + std::to_wstring(PUGIXML_VERSION % 1000 / 10), L"MIT License", IDR_LICENSE_PUGIXML},
		{L"libmysofa", std::move(mysofa_version), L"BSD 3-Clause License", IDR_LICENSE_LIBMYSOFA},
		// A part of libmysofa under a notice of its own
		{L"kdtree", L"", L"BSD 3-Clause License", IDR_LICENSE_KDTREE},
		{L"PFFFT", L"1.3.1", L"BSD-like (FFTPACKv5)", IDR_LICENSE_PFFFT},
		{L"zlib", L"" ZLIB_VERSION, L"zlib License", IDR_LICENSE_ZLIB},
		{L"TH K\U000000F6ln KU 100 HRTF set", L"", L"CC BY-SA 3.0", IDR_LICENSE_THK_KU100},
	};
}

}
