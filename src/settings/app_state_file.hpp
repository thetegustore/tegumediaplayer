#pragma once

#include "settings/app_state.hpp"
#include "settings/json_file.hpp"

#include <filesystem>

namespace tegu {

// The remembered state, kept in a JSON file apart from the settings. The file holds the volume in
// whole percent.
class app_state_file {
public:
	explicit app_state_file(std::filesystem::path path);

	// %APPDATA%\Tegu Media Player\state.json, or an empty path when Windows doesn't give the folder
	static std::filesystem::path default_path();

	const std::filesystem::path& path() const { return m_file.path(); }

	// A missing or unreadable file gives the defaults, and so does each value the file lacks or
	// holds with the wrong type. A window place without area is left out, and so are the positions
	// past max_positions.
	app_state load();

	// Replaces the file, creating its folder when needed. Returns false when it can't be written,
	// and then the file keeps what it held.
	bool save(const app_state& values);

private:
	json_file m_file;
};

}
