#include "plugins/file_handlers.hpp"

#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <algorithm>

namespace tegu {

std::string plugin_id(const plugin_description& plugin) {
	return to_utf8(plugin.path.stem().wstring());
}

std::string handler_name(const std::string& handler, std::span<const plugin_description> plugins) {
	if (handler == ffmpeg_id)
		return to_utf8(ui_string(str::file_handlers::ffmpeg_name));
	for (const plugin_description& plugin : plugins) {
		if (plugin_id(plugin) == handler)
			return plugin.name;
	}
	return handler;
}

std::vector<std::string> claiming_handlers(std::span<const plugin_description> plugins, const std::filesystem::path& file, std::span<const uint8_t> header) {
	std::vector<std::string> claiming;
	for (const plugin_description& plugin : plugins) {
		if (plugin_claims(plugin, file, header))
			claiming.push_back(plugin_id(plugin));
	}
	claiming.push_back(ffmpeg_id);
	return claiming;
}

std::string settled_handler(std::span<const std::string> claiming, std::span<const remembered_handler> remembered, const std::filesystem::path& file) {
	if (claiming.size() == 1)
		return claiming.front();
	std::string extension = file_extension(file);
	for (const remembered_handler& r : remembered) {
		if (r.extension == extension && std::find(claiming.begin(), claiming.end(), r.handler) != claiming.end())
			return r.handler;
	}
	return {};
}

}
