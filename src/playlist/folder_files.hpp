#pragma once

#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>

namespace tegu {

// Whether a file belongs in a playlist, from its extension as file_extension() gives it
using extension_filter = std::function<bool(std::string_view extension)>;

// The files in the folder whose extensions pass the filter, in the folder's subfolders too when
// asked, in the order File Explorer sorts names, with numbers by their value. A folder comes after
// the files beside it. Subfolders reached through links and junctions are left out.
std::vector<std::filesystem::path> files_in_folder(const std::filesystem::path& folder, const extension_filter& wanted, bool subfolders);

}
