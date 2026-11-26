#include "app/about/third_party.hpp"

#include "ffmpeg/ffmpeg.hpp"
#include "resource.h"
#include "util/utf8.hpp"

#include <nlohmann/json_fwd.hpp>
#include <pugixml.hpp>

namespace tegu {

std::vector<third_party_library> third_party_libraries() {
	return {
		{L"FFmpeg", from_utf8(av_version_info()), L"GNU Lesser General Public License, version 3 or later", IDR_LICENSE_FFMPEG},
		{L"JSON for Modern C++",
			std::to_wstring(NLOHMANN_JSON_VERSION_MAJOR) + L"." + std::to_wstring(NLOHMANN_JSON_VERSION_MINOR) + L"." + std::to_wstring(NLOHMANN_JSON_VERSION_PATCH),
			L"MIT License", IDR_LICENSE_NLOHMANN_JSON},
		// PUGIXML_VERSION holds the major version times 1000 plus the minor version times 10
		{L"pugixml", std::to_wstring(PUGIXML_VERSION / 1000) + L"." + std::to_wstring(PUGIXML_VERSION % 1000 / 10), L"MIT License", IDR_LICENSE_PUGIXML},
	};
}

}
