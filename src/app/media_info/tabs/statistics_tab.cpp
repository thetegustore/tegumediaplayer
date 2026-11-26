// How playback goes, counted from the file opening

#include "app/media_info/info_tabs.hpp"
#include "app/media_info/list_tab.hpp"

#include "ui_strings.hpp"
#include "util/number_text.hpp"

namespace tegu {

std::vector<info_group> statistics_groups(const media_info&, const playback_statistics& stats) {
	namespace s = str::statistics_tab;
	std::vector<info_group> groups;
	groups.push_back({std::wstring(ui_string(s::input)),
		{
			{std::wstring(ui_string(s::read_from_file)), size_text(stats.bytes_read)},
			{std::wstring(ui_string(s::read_rate)), bitrate_text(stats.read_rate)},
		}});
	if (stats.video_stream >= 0) {
		groups.push_back({std::wstring(ui_string(s::video)),
			{
				{std::wstring(ui_string(s::decoded_frames)), count_text(stats.video_decoded)},
				{std::wstring(ui_string(s::shown_frames)), count_text(stats.video_shown)},
				{std::wstring(ui_string(s::skipped_frames)), count_text(stats.video_skipped)},
			}});
	}
	if (stats.audio_stream >= 0) {
		groups.push_back({std::wstring(ui_string(s::audio)),
			{
				{std::wstring(ui_string(s::decoded_blocks)), count_text(stats.audio_decoded)},
				{std::wstring(ui_string(s::audio_gaps)), count_text(stats.audio_gaps)},
			}});
	}
	return groups;
}

std::unique_ptr<info_tab> make_statistics_tab() {
	return std::make_unique<list_tab>(info_tab_id::statistics, ui_string(str::statistics_tab::title), statistics_list_id, statistics_groups);
}

}
