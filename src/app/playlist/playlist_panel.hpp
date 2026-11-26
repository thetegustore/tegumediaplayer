#pragma once

#include "app/theme/window_theme.hpp"
#include "playlist/playlist.hpp"
#include "settings/app_state.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

#include <windows.h>
#include <commctrl.h>

namespace tegu {

// The playlist beside the video: the items, with the one that plays in bold, buttons under them
// to add, remove and move items, and a left edge that drags the panel's width. It shows the
// playlist it is given and reports what the user does on it through its callbacks, which change
// the playlist and then call refresh().
//
// The list has a column for each item's title, which takes the width the others leave, and the
// columns the user turns on from the header's context menu, which the user can widen.
//
// In the list, Enter and a double-click play an item, Delete removes the chosen items, Alt+Up and
// Alt+Down move them, Ctrl+A chooses every item, and Escape hands the keyboard back to the window
// under the panel. Dragging chosen items moves them, and files dropped on the panel go at the end
// of the playlist.
class playlist_panel {
public:
	struct callbacks {
		std::function<void(size_t index)> play;
		std::function<void(std::vector<std::filesystem::path> paths)> add; // files, folders and playlists, for the end
		std::function<void(std::vector<size_t> indices)> remove;          // in the order of the list
		std::function<size_t(std::vector<size_t> indices, size_t to)> move; // as playlist::move()
		std::function<void()> save;
		std::function<void()> clear;
		std::function<void()> width_changed; // while the edge is dragged
		std::function<void()> leave;         // Escape in the list
	};

	// Children of the panel that tests and the main window look for
	enum control_id : int {
		list_id = 100,
		add_id = 101,
		remove_id = 102,
		move_up_id = 103,
		move_down_id = 104,
	};

	// Width in pixels at 96 DPI, at first and at least
	static constexpr int default_width = 280;
	static constexpr int min_width = 140;

	playlist_panel() = default;
	~playlist_panel();

	playlist_panel(const playlist_panel&) = delete;
	playlist_panel& operator=(const playlist_panel&) = delete;

	// Makes the panel, hidden, as a child of the parent. The panel reads the playlist, which must
	// outlive it.
	bool create(HINSTANCE instance, HWND parent, const playlist& items, callbacks cb);
	HWND hwnd() const { return m_hwnd; }
	HWND list() const { return m_list; }

	// Whether the user wants the panel beside the video. The parent places and shows it.
	bool shown() const { return m_shown; }
	void set_shown(bool shown) { m_shown = shown; }

	// The width the user dragged the panel to, in pixels at 96 DPI and at the window's DPI. The parent
	// may give it less room.
	int width_96() const { return m_width; }
	void set_width_96(int width);
	int width() const;

	// The columns after the title, in the order they show. Columns of IDs the panel doesn't know are
	// left out, and the rest come in the panel's order.
	const std::vector<playlist_column>& columns() const { return m_columns; }
	void set_columns(std::vector<playlist_column> columns);

	// Shows the playlist again after its items or the current item changed
	void refresh();

	// Chooses the items from first on, and brings the first into view
	void select(size_t first, size_t count);

	// The chosen items, in the order of the list
	std::vector<size_t> selected() const;

	// Draws the panel in the dark or the light color mode.
	void apply_theme(bool dark);
	void dpi_changed();

	// Whether the window is the panel or one of its controls
	bool contains(HWND window) const;

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK list_proc(HWND list, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref);
	bool list_key(WPARAM key);
	void layout();
	void update_font();
	void update_buttons();
	void show_menu(POINT screen);
	void show_column_menu(POINT screen);
	void make_columns();
	void column_resized(int column);
	void add_files();
	void remove_selected();
	void move_selected(int direction);
	void move_to(size_t to);
	void play_focused();
	bool on_edge(POINT client) const;
	std::optional<size_t> drop_index(POINT list_point) const;

	// playlist_panel_paint.cpp
	LRESULT draw_list(NMLVCUSTOMDRAW& draw);
	LRESULT draw_button(NMCUSTOMDRAW& draw);
	void paint(HDC dc);

	HWND m_hwnd = nullptr;
	HWND m_list = nullptr;
	HWND m_buttons[4] = {}; // add, remove, move up, move down
	HWND m_tooltip = nullptr;
	HFONT m_font = nullptr;
	HFONT m_bold_font = nullptr; // the item that plays
	window_theme m_theme;
	const playlist* m_items = nullptr;
	callbacks m_cb;

	bool m_shown = false;
	int m_width = default_width;
	std::vector<playlist_column> m_columns;
	bool m_laying_out = false; // while layout() sets the columns' widths
	bool m_resizing = false;
	int m_resize_offset = 0; // from the pointer to the panel's left edge while resizing

	bool m_dragging = false;              // chosen items
	std::optional<size_t> m_drop_index;  // where dragged items would go, size() for the end
};

}
