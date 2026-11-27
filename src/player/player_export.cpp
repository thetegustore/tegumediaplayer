// What an export of the open file reads, which is made apart from the playback

#include "export/plugin_pcm_source.hpp"
#include "player/player.hpp"
#include "player/session.hpp"

#include <algorithm>

namespace tegu {

bool player::has_audio() const {
	std::shared_ptr<session> s = current();
	return s && s->opened && s->has_audio;
}

std::vector<export_format> player::export_formats() const {
	std::vector<plugin_description> usable = usable_plugins();
	std::vector<export_format> formats = tegu::export_formats(usable);
	for (export_format& format : formats) {
		auto given = m_plugin_settings.find(plugin_id(format.plugin));
		format.settings = setting_values(format.plugin.settings.settings, given == m_plugin_settings.end() ? plugin_setting_values() : given->second);
		format.host_executable = m_plugin_host;
	}
	return formats;
}

pcm_source::format player::export_source_format() const {
	std::shared_ptr<session> s = current();
	if (!s || !s->opened || !s->has_audio)
		return {};
	return {s->audio_sample_rate, int(s->audio_speakers.size()), s->audio_speakers};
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
	if (plugin == usable.end())
		return {};

	// The plugin plays the file in a process of its own, with the settings the player's plugin has
	auto given = m_plugin_settings.find(s->handler);
	std::vector<std::string> values = setting_values(plugin->settings.settings, given == m_plugin_settings.end() ? plugin_setting_values() : given->second);
	return [path, plugin = *plugin, values = std::move(values), host = m_plugin_host, sub_track = s->sub_track, audio_track = s->audio_track.load()](std::string& error) -> std::unique_ptr<pcm_source> {
		return plugin_pcm_source::open(host, plugin, values, path, sub_track, audio_track, error);
	};
}

}
