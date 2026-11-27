#pragma once

#include "player/player.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_catalog.hpp"

#include <windows.h>

#include <filesystem>
#include <vector>

namespace tegu::test {

// The plugins that come with the player, for tests that play or describe media files. The build puts
// them in the plugins folder next to the tests. Their processes run the test's own executable, so
// the test's wmain hands plugin_host_argument to run_plugin_host.

inline constexpr char ffmpeg_plugin_id[] = "ffmpeg";

inline std::filesystem::path executable_path() {
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	return path;
}

// The FFmpeg plugin alone, as a list to give a player or a describer
inline std::vector<plugin_description> ffmpeg_plugin() {
	std::vector<plugin_description> plugins = find_plugins(executable_path().parent_path() / L"plugins");
	std::erase_if(plugins, [](const plugin_description& plugin) { return plugin_id(plugin) != ffmpeg_plugin_id; });
	return plugins;
}

// Lets the player play files with the FFmpeg plugin, with the plugin's ID as the handler
inline void use_ffmpeg_plugin(player& p) {
	p.set_plugins(ffmpeg_plugin(), executable_path());
}

}
