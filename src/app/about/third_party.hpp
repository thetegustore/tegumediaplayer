#pragma once

#include <string>
#include <vector>

namespace tegu {

// A library the player ships with, and the license it comes under
struct third_party_library {
	std::wstring name;
	std::wstring version; // as the library reports it, empty for a part of another library
	std::wstring license;
	int license_resource; // the RCDATA resource that holds the license text
};

std::vector<third_party_library> third_party_libraries();

}
