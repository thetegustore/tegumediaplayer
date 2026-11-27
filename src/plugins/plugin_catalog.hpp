#pragma once

#include "plugins/plugin_settings.hpp"

#include <tegu/message.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tegu {

// Bytes at an offset that mark a file as a plugin's format
struct plugin_pattern {
	uint32_t file_offset = 0;
	std::string bytes;
};

// A file format a plugin's encoder writes, as its role declares it
struct plugin_encoder_format {
	struct quality {
		msg::quality_kind kind;
		int value;

		bool operator==(const quality&) const = default;
	};

	std::string id;
	std::string name;
	std::string extension; // without the dot
	std::vector<quality> qualities;
	size_t default_quality = 0; // an index into the qualities
	std::vector<int> sample_rates; // in Hz, empty for any
	int max_channels = 8;
	bool holds_tags = false;
	bool holds_cover = false;
};

// A plugin DLL, as its info section describes it
struct plugin_description {
	std::filesystem::path path;
	std::string name;
	std::string version;

	// The kinds of the roles it declares, as msg::role_kind numbers. A plugin of a later version may
	// declare kinds this player doesn't know, which the player shows and leaves unused.
	std::vector<int64_t> roles;
	bool has_role(msg::role_kind kind) const { return std::find(roles.begin(), roles.end(), int64_t(kind)) != roles.end(); }

	// Of the role that plays files
	std::vector<std::string> extensions; // in lowercase, without dots
	int priority = 0;
	std::vector<plugin_pattern> patterns;
	bool fallback = false; // tries any file, beside the extensions and patterns

	// Of the role that encodes, in the role's order
	std::vector<plugin_encoder_format> encoder_formats;

	plugin_settings_layout settings; // what the user can set in the options window
};

// How much of a file's start choose_plugin() looks at for patterns
inline constexpr size_t file_header_size = 4096;

// The first file_header_size bytes of the file, or fewer for a shorter file or one that can't be read
std::vector<uint8_t> read_file_header(const std::filesystem::path& file);

// Reads a plugin's info from the messages of its info section. Returns nothing and sets the reason
// when the info is damaged or has no name.
std::optional<plugin_description> parse_plugin_info(std::span<const uint8_t> section, std::string& error);

// Reads a plugin's info from its DLL file without running any of its code. Returns nothing and sets
// the reason when the file isn't a 64-bit plugin DLL of this version of the interface.
std::optional<plugin_description> read_plugin(const std::filesystem::path& path, std::string& error);

// The plugins in the folder, the highest priority first. A plugin is a DLL in the folder, or a DLL in a
// folder of the same name in it, such as ffmpeg/ffmpeg.dll, with the DLLs it depends on beside it.
// Files that aren't plugins are left out.
std::vector<plugin_description> find_plugins(const std::filesystem::path& folder);

// Whether the plugin claims the file, from its path and the first file_header_size bytes or fewer:
// the plugin tries any file, or one of its patterns matches the header, or the file's extension is
// one of the plugin's.
bool plugin_claims(const plugin_description& plugin, const std::filesystem::path& file, std::span<const uint8_t> header);

// A file's extension as plugin_description::extensions holds them: in lowercase, without the dot,
// and empty for a file without one
std::string file_extension(const std::filesystem::path& file);

}
