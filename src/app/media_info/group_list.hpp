#pragma once

#include "app/media_info/info_tabs.hpp"

#include <string>
#include <vector>

#include <windows.h>

namespace tegu {

// A list view of labeled values under group headings, for the tabs of the media information window
// that list what they show. Without groups it says that no file is open. Ctrl+C copies the chosen
// rows as text, and Ctrl+A chooses them all.
class group_list {
public:
	// Makes the list in the window, hidden.
	void create(HWND window, int id);

	HWND hwnd() const { return m_list; }

	// Fills the area, with the values taking the width the names leave.
	void layout(const RECT& area, HFONT font);

	// Shows the groups. While the rows stay the same and only values and headings change, such as
	// while statistics count, the list keeps its scroll position and chosen rows.
	void set_groups(const std::vector<info_group>& groups);

	// The chosen rows as Ctrl+C copies them, under the headings of their groups
	std::wstring selected_text() const;

	// A notification from a control of the window. Returns true and sets the result when the
	// control is the list and the list acted on it.
	bool notify(const NMHDR& header, LRESULT& result);

private:
	HWND m_list = nullptr;
};

}
