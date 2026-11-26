#pragma once

#include "app/theme/palette.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace tegu {

// What the media information window describes
struct media_snapshot {
	std::shared_ptr<const media_info> info; // null while no file is open
	playback_statistics stats;
};

// A heading in a list of the media information window with the labeled values under it
struct info_group {
	std::wstring title;
	std::vector<info_field> fields;
};

enum class info_tab_id {
	general,
	metadata,
	codec,
	statistics,
};

// IDs of the tabs' controls
enum info_control_id : int {
	metadata_list_id = 110,
	codec_list_id,
	statistics_list_id,
	title_field_id = 120,
	artist_field_id,
	album_field_id,
	date_field_id,
	genre_field_id,
	track_field_id,
	track_total_field_id,
	publisher_field_id,
	language_field_id,
	copyright_field_id,
	encoded_by_field_id,
	comments_field_id,
	cover_art_id,
};

// A tab of the media information window. The window makes each tab's controls once, shows only
// the chosen tab's, and has the shown tab describe the file whenever it refreshes.
class info_tab {
public:
	virtual ~info_tab() = default;

	virtual info_tab_id id() const = 0;
	virtual std::wstring_view title() const = 0;

	// Makes the tab's controls in the window, hidden.
	virtual void create(HWND window) = 0;
	virtual void layout(const RECT& area, HFONT font) = 0;
	virtual void show(bool visible) = 0;

	// The control that takes the keyboard when the tab shows
	virtual HWND focus() const = 0;

	virtual void refresh(const media_snapshot& now) = 0;

	// The window's colors changed, such as to the dark mode. Controls that Windows draws follow by
	// themselves, and a tab redraws what it draws itself.
	virtual void colors_changed(const palette& /*colors*/) {}

	// A notification from a control of the window. Returns true and sets the result when the
	// control is the tab's and the tab acted on it.
	virtual bool notify(const NMHDR& /*header*/, LRESULT& /*result*/) { return false; }
};

// The tabs in the order the window shows them
std::vector<std::unique_ptr<info_tab>> make_info_tabs();

// Each tab's own file makes it
std::unique_ptr<info_tab> make_general_tab();
std::unique_ptr<info_tab> make_metadata_tab();
std::unique_ptr<info_tab> make_codec_tab();
std::unique_ptr<info_tab> make_statistics_tab();

// What the tabs that list groups show
std::vector<info_group> metadata_groups(const media_info& info, const playback_statistics& stats);
std::vector<info_group> codec_groups(const media_info& info, const playback_statistics& stats);
std::vector<info_group> statistics_groups(const media_info& info, const playback_statistics& stats);

}
