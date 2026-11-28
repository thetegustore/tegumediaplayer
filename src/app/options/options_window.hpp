#pragma once

#include "app/options/options_page.hpp"
#include "app/theme/window_theme.hpp"
#include "settings/settings.hpp"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace tegu {

// The window for changing the player's options: a list of categories beside the chosen category's
// page, with Save and Cancel. Each change takes effect at once. Save keeps the changes, and Cancel,
// Escape and the close box put back the settings the window opened with. It doesn't block its
// owner, so the app's message loop passes it keys through IsDialogMessage, which gives it Tab,
// Enter and Escape.
class options_window {
public:
	struct callbacks {
		// The settings to use now: what the pages show after a change, or the settings the window
		// opened with when it closes without Save.
		std::function<void(const settings& values)> change;

		// Save was pressed. The settings hold what the pages show.
		std::function<void(const settings& values)> save;

		// The window closed, after save or after change put the opening settings back. The callback
		// may destroy the options_window.
		std::function<void()> closed;
	};

	// Children other than the IDOK and IDCANCEL buttons
	enum control_id : int {
		category_list_id = 100,
		heading_id = 101,
	};

	options_window() = default;
	~options_window();

	options_window(const options_window&) = delete;
	options_window& operator=(const options_window&) = delete;

	// Makes the window, hidden, over the owner, on the first page. The Plugins page lists the plugins.
	bool create(HINSTANCE instance, HWND owner, const settings& values, std::span<const plugin_description> plugins, callbacks cb);

	HWND hwnd() const { return m_hwnd; }

	// The area beside the category list that holds the pages' controls, and scrolls a page taller
	// than itself
	HWND page_area() const { return m_pages_area; }

	// Shows the window in front of its owner, with the keyboard on it.
	void show();

	// The id of the page on show
	std::string_view current_page() const;

	// Shows the window in the dark or the light color mode. It starts light.
	void apply_theme(bool dark) { m_theme.apply(m_hwnd, dark); }

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	LRESULT handle_pages_area(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	void select_page(size_t index);
	void update_fonts();
	void layout();

	// Places the page on show, or every page, in their area, the page on show scrolled by m_scroll,
	// and sets the scroll bar
	void layout_pages(bool all_pages, bool redraw_scrollbar = true);
	void scroll_to(int position);

	// Scrolls the page so a control of it that got the keyboard focus shows
	void scroll_into_view(HWND control);
	settings shown_values() const;

	HWND m_hwnd = nullptr;
	HWND m_pages_area = nullptr;
	int m_scroll = 0; // pixels the page on show is scrolled up by
	HWND m_list = nullptr;
	HWND m_heading = nullptr;
	HWND m_save = nullptr;
	HWND m_cancel = nullptr;
	HFONT m_font = nullptr;
	HFONT m_heading_font = nullptr;

	settings m_opening_values; // put back when the window closes without Save
	bool m_loaded = false;     // the pages show the settings, so their changes are the user's
	bool m_saved = false;
	callbacks m_cb;
	window_theme m_theme;
	std::vector<std::unique_ptr<options_page>> m_pages;
	size_t m_current = 0;
};

}
