#pragma once

#include "settings/json_file.hpp"
#include "settings/settings.hpp"

#include <filesystem>

namespace tegu {

// The settings, kept in a JSON file
class settings_file {
public:
	explicit settings_file(std::filesystem::path path);

	// %APPDATA%\Tegu Media Player\settings.json, or an empty path when Windows doesn't give the
	// folder
	static std::filesystem::path default_path();

	const std::filesystem::path& path() const { return m_file.path(); }

	// A missing or unreadable file gives the defaults, and so does each value the file lacks or
	// holds with the wrong type.
	settings load();

	// Whether the file, as loaded, comes from before playlists and turned repeat on when the player
	// started, which repeated the file. The state file remembers repeat now, and saving leaves it out.
	bool repeated_file() const;

	// Replaces the file, creating its folder when needed. Returns false when it can't be written,
	// and then the file keeps what it held.
	bool save(const settings& values);

private:
	json_file m_file;
};

}
