// What an export of the open file reads, which is made apart from the playback

#include "export/ffmpeg_pcm_source.hpp"
#include "export/plugin_pcm_source.hpp"
#include "player/player.hpp"
#include "player/session.hpp"

#include <algorithm>

namespace tegu {

bool player::has_audio() const {
	std::shared_ptr<session> s = current();
	return s && s->opened && s->has_audio;
}

player::export_source_factory player::export_source() const {
	if (!has_audio())
		return {};
	std::shared_ptr<session> s = current();
	if (!s)
		return {};
	std::wstring path = s->path;

	std::vector<plugin_description> usable = usable_plugins();
	auto plugin = std::find_if(usable.begin(), usable.end(), [&](const plugin_description& p) { return plugin_id(p) == s->handler; });
	if (s->handler == ffmpeg_id || plugin == usable.end()) {
		int stream = s->audio_stream;
		return [path, stream](std::string& error) -> std::unique_ptr<pcm_source> { return ffmpeg_pcm_source::open(path, stream, error); };
	}

	// The plugin plays the file in a process of its own, with the settings the player's plugin has
	auto given = m_plugin_settings.find(s->handler);
	std::vector<std::string> values = setting_values(plugin->settings.settings, given == m_plugin_settings.end() ? plugin_setting_values() : given->second);
	return [path, plugin = *plugin, values = std::move(values), host = m_plugin_host, sub_track = s->sub_track, audio_track = s->audio_track.load()](std::string& error) -> std::unique_ptr<pcm_source> {
		return plugin_pcm_source::open(host, plugin, values, path, sub_track, audio_track, error);
	};
}

}
