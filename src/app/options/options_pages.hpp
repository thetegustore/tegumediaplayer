#pragma once

#include "app/options/options_page.hpp"
#include "plugins/plugin_catalog.hpp"

#include <memory>
#include <span>
#include <vector>

namespace tegu {

// The options window's categories, in the order it lists them, with the plugins the player found.
// Each plugin with settings gets a page of its own after Plugins.
std::vector<std::unique_ptr<options_page>> make_options_pages(std::span<const plugin_description> plugins);

// Each page's own file makes it
std::unique_ptr<options_page> make_general_page();
std::unique_ptr<options_page> make_playback_page();
std::unique_ptr<options_page> make_playlist_page();
std::unique_ptr<options_page> make_video_page();
std::unique_ptr<options_page> make_audio_page();
std::unique_ptr<options_page> make_plugins_page(std::span<const plugin_description> plugins);
std::unique_ptr<options_page> make_plugin_settings_page(plugin_description plugin);

}
