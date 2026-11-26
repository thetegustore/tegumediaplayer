#include "settings/app_data.hpp"

#include <windows.h>
#include <shlobj.h>

namespace tegu {

std::filesystem::path app_data_file(const wchar_t* name) {
	PWSTR app_data = nullptr;
	std::filesystem::path path;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &app_data)))
		path = std::filesystem::path(app_data) / L"Tegu Media Player" / name;
	CoTaskMemFree(app_data);
	return path;
}

}
