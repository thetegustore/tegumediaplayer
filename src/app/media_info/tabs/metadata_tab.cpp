// What describes the file as a whole besides its streams, such as its tags and chapters

#include "app/media_info/info_tabs.hpp"
#include "app/media_info/list_tab.hpp"

#include "ui_strings.hpp"

namespace tegu {

std::vector<info_group> metadata_groups(const media_info& info, const playback_statistics&) {
	namespace s = str::metadata_tab;
	std::vector<info_group> groups;
	groups.push_back({std::wstring(ui_string(s::file)), info.file});
	if (!info.tags.empty())
		groups.push_back({std::wstring(ui_string(s::tags)), info.tags});
	if (!info.chapters.empty())
		groups.push_back({std::wstring(ui_string(s::chapters)), info.chapters});
	if (!info.sub_tracks.empty())
		groups.push_back({std::wstring(ui_string(s::sub_tracks)), info.sub_tracks});
	return groups;
}

std::unique_ptr<info_tab> make_metadata_tab() {
	return std::make_unique<list_tab>(info_tab_id::metadata, ui_string(str::metadata_tab::title), metadata_list_id, metadata_groups);
}

}
