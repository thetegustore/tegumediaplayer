#include "app/options/options_pages.hpp"

namespace tegu {

std::vector<std::unique_ptr<options_page>> make_options_pages(std::span<const plugin_description> plugins) {
	std::vector<std::unique_ptr<options_page>> pages;
	pages.push_back(make_general_page());
	pages.push_back(make_playback_page());
	pages.push_back(make_playlist_page());
	pages.push_back(make_video_page());
	pages.push_back(make_audio_page());
	pages.push_back(make_plugins_page(plugins));
	for (const plugin_description& plugin : plugins) {
		if (!plugin.settings.settings.empty())
			pages.push_back(make_plugin_settings_page(plugin));
	}
	return pages;
}

}
