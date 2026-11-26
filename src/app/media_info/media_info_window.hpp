#pragma once

#include "app/media_info/info_tabs.hpp"
#include "app/theme/window_theme.hpp"

#include <functional>
#include <memory>
#include <vector>

#include <windows.h>

namespace tegu {

// The window that describes the open file and how it plays, with a tab for each side of it and the
// file's location under them. It asks its source again every second and whenever refresh() is
// called, so it follows the file that plays. Like the options window, it doesn't block its owner and
// gets its keys through IsDialogMessage.
class media_info_window {
public:
	// Children other than the IDOK button, which closes the window, and the tabs' own controls
	enum control_id : int {
		tab_id = 100,
		location_id = 101,
	};

	media_info_window() = default;
	~media_info_window();

	media_info_window(const media_info_window&) = delete;
	media_info_window& operator=(const media_info_window&) = delete;

	// Makes the window, hidden, over the owner, on the first tab. The closed callback runs when the
	// user closes it, and may destroy the media_info_window.
	bool create(HINSTANCE instance, HWND owner, std::function<media_snapshot()> source, std::function<void()> closed);

	HWND hwnd() const { return m_hwnd; }

	// Shows the window in front of its owner on the tab, with the keyboard on the tab.
	void show(info_tab_id tab);

	info_tab_id current_tab() const;

	// Asks the source for what to show now.
	void refresh();

	// Shows the window in the dark or the light color mode. It starts light.
	void apply_theme(bool dark);

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	void select_tab(size_t index);
	void update_fonts();
	void layout();

	HWND m_hwnd = nullptr;
	HWND m_tab_strip = nullptr;
	HWND m_location_label = nullptr;
	HWND m_location = nullptr;
	HWND m_close = nullptr;
	HFONT m_font = nullptr;

	std::function<media_snapshot()> m_source;
	std::function<void()> m_closed;
	std::vector<std::unique_ptr<info_tab>> m_tabs;
	size_t m_current = 0; // index of the tab on show
	window_theme m_theme;
};

}
