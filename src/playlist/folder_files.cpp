#include "playlist/folder_files.hpp"

#include "plugins/plugin_catalog.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <system_error>

namespace tegu {

std::vector<std::filesystem::path> files_in_folder(const std::filesystem::path& folder, const extension_filter& wanted, bool subfolders) {
	std::vector<std::filesystem::path> files;
	std::vector<std::filesystem::path> folders;
	std::error_code error;
	for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
		const std::filesystem::directory_entry& entry = *it;
		std::error_code status_error;
		if (entry.is_directory(status_error)) {
			// Links and junctions are left out, since they can lead back to a folder above
			if (subfolders && entry.symlink_status(status_error).type() == std::filesystem::file_type::directory)
				folders.push_back(entry.path());
		} else if (entry.is_regular_file(status_error) && wanted(file_extension(entry.path()))) {
			files.push_back(entry.path());
		}
	}

	auto by_name = [](const std::filesystem::path& a, const std::filesystem::path& b) { return StrCmpLogicalW(a.filename().c_str(), b.filename().c_str()) < 0; };
	std::sort(files.begin(), files.end(), by_name);
	std::sort(folders.begin(), folders.end(), by_name);
	for (const std::filesystem::path& sub : folders) {
		std::vector<std::filesystem::path> inside = files_in_folder(sub, wanted, true);
		files.insert(files.end(), inside.begin(), inside.end());
	}
	return files;
}

}
