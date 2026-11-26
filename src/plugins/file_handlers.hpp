#pragma once

#include "plugins/plugin_catalog.hpp"

#include <span>
#include <string>
#include <vector>

namespace tegu {

// What plays a file: a plugin, named by its ID, or the built-in FFmpeg player, which counts as a
// handler of every file.

// The ID of the built-in FFmpeg player. File names can't hold the colon, so no plugin has it.
inline constexpr char ffmpeg_id[] = ":ffmpeg";

// A plugin's ID: its DLL's file name without the extension, which stays the same across versions
std::string plugin_id(const plugin_description& plugin);

// The name to show for a handler, in UTF-8: the plugin's name, the built-in player's name, or the ID
// itself for a plugin that isn't in the list
std::string handler_name(const std::string& handler, std::span<const plugin_description> plugins);

// The handler the user chose to always open files with the extension
struct remembered_handler {
	std::string extension; // as file_extension() gives it
	std::string handler;   // a plugin's ID or ffmpeg_id

	bool operator==(const remembered_handler&) const = default;
};

// The IDs of the handlers that claim the file: the plugins that claim it, in the order of the list,
// then FFmpeg
std::vector<std::string> claiming_handlers(std::span<const plugin_description> plugins, const std::filesystem::path& file, std::span<const uint8_t> header);

// The handler to open the file with without asking: the only one that claims it, or the one
// remembered for its extension while that one still claims it. Empty when the user should choose.
std::string settled_handler(std::span<const std::string> claiming, std::span<const remembered_handler> remembered, const std::filesystem::path& file);

}
