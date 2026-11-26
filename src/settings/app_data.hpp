#pragma once

#include <filesystem>

namespace tegu {

// The path of the named file in %APPDATA%\Tegu Media Player, where the player keeps its files. Empty
// when Windows doesn't give the roaming application data folder.
std::filesystem::path app_data_file(const wchar_t* name);

}
