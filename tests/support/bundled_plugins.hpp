#pragma once

#include "export/export_format.hpp"
#include "export/plugin_pcm_source.hpp"
#include "player/player.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_catalog.hpp"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace tegu::test {

// The plugins that come with the player, for tests that play, describe or export media files. The
// build puts them in the plugins folder next to the tests. Their processes run the test's own
// executable, so the test's wmain hands plugin_host_argument to run_plugin_host.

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

// The formats the plugins' encoders write, with their default settings, in processes that run this
// program
inline std::vector<export_format> plugin_export_formats(std::span<const plugin_description> plugins) {
	std::vector<export_format> formats = export_formats(plugins);
	for (export_format& format : formats) {
		format.settings = setting_values(format.plugin.settings.settings, {});
		format.host_executable = executable_path();
	}
	return formats;
}

inline std::vector<export_format> ffmpeg_export_formats() {
	return plugin_export_formats(ffmpeg_plugin());
}

// The format of the ID, which the formats have
inline const export_format& format_of(const std::vector<export_format>& formats, std::string_view id) {
	return *std::ranges::find_if(formats, [&](const export_format& f) { return f.format.id == id; });
}

// A file's audio as the FFmpeg plugin decodes it, all of it
struct decoded_audio {
	pcm_source::format format;
	std::vector<float> samples;
	export_metadata metadata;
};

inline std::optional<decoded_audio> decode_with_ffmpeg_plugin(const std::filesystem::path& path, std::string& error) {
	std::vector<plugin_description> plugins = ffmpeg_plugin();
	if (plugins.empty()) {
		error = "no FFmpeg plugin";
		return std::nullopt;
	}
	std::unique_ptr<plugin_pcm_source> source = plugin_pcm_source::open(executable_path(), plugins.front(), {}, path.wstring(), 0, -1, error);
	if (!source)
		return std::nullopt;
	decoded_audio result{source->pcm_format(), {}, source->metadata()};
	std::vector<float> chunk(4096 * size_t(std::max(result.format.channels, 1)));
	for (;;) {
		size_t read = 0;
		if (!source->read(chunk.data(), 4096, read)) {
			error = source->error();
			return std::nullopt;
		}
		if (read == 0)
			return result;
		result.samples.insert(result.samples.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(read * size_t(result.format.channels)));
	}
}

}
