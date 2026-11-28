#pragma once

#include "app/theme/palette.hpp"
#include "app/theme/window_theme.hpp"
#include "settings/app_state.hpp"

#include <functional>
#include <string>

#include <windows.h>
#include <uxtheme.h>

namespace tegu {

// The strip under the video, in the system's visual style, light or dark, with the controls of
// playback. It shows the playback state it is given and reports what the user does on it through
// its callbacks.
class control_bar {
public:
	struct callbacks {
		std::function<void()> toggle_pause;
		std::function<void()> previous_item;
		std::function<void()> next_item;
		std::function<void(double seconds, bool done)> seek; // done is false while dragging
		std::function<void()> toggle_mute;
		std::function<void(float volume)> volume; // above 1 when dragged past the end of the meter
		std::function<void(double speed)> speed; // above 0, and beyond the slider's range when typed
		std::function<void()> cycle_repeat;
		std::function<void()> toggle_shuffle;
		std::function<void()> toggle_playlist;
		std::function<void()> toggle_remaining_time; // the length was clicked
		std::function<void()> toggle_fullscreen;
		std::function<void()> mouse_activity;
	};

	struct state {
		bool has_media = false;
		bool has_items = false;     // the playlist isn't empty, so play can start it without media
		bool has_previous = false;  // item in the playlist
		bool has_next = false;
		bool paused = true;
		double position = 0;
		double duration = 0; // NAN when unknown
		float volume = 1; // as the player takes it, with 1 for 100%
		double speed = 1; // as the player takes it, with 1 for the media's own speed
		bool muted = false;
		repeat_mode repeat = repeat_mode::off;
		bool shuffle = false;
		bool playlist_shown = false;
		bool fullscreen = false;
		bool remaining_time = false; // shows the time left in place of the length

		bool operator==(const state&) const = default;
	};

	// The parts of the bar that take the mouse or show text. The buttons come first, mute last.
	enum class part { play, previous, next, fullscreen, repeat, shuffle, playlist, mute, volume, seek, elapsed, duration, speed };

	// Height in pixels at 96 DPI
	static constexpr int default_height = 62;

	// The control ID of the box the speed can be typed into. Enter or leaving the box sets the speed
	// it holds, and Escape or text that is no speed puts back the speed the box showed.
	static constexpr int speed_box_id = 100;

	control_bar() = default;
	~control_bar();

	control_bar(const control_bar&) = delete;
	control_bar& operator=(const control_bar&) = delete;

	bool create(HINSTANCE instance, HWND parent, callbacks cb);
	HWND hwnd() const { return m_hwnd; }

	// Height in pixels at the bar's current DPI
	int height() const;

	void set_state(const state& st);
	void dpi_changed();

	// Draws the bar in the dark or the light color mode.
	void set_dark(bool dark);
	bool dragging() const { return m_drag != drag::none; }

	// Where the part is, in the bar's client coordinates
	RECT part_rect(part p) const;

	// Where the mouse pointer is, for what the mouse wheel and the arrow keys change: one of the
	// controls that take them, the blank rest of the bar, or off the bar
	enum class area { off_bar, blank, seek, speed, volume };

	// The area at the point, in the bar's client coordinates. Never off_bar.
	area area_at(POINT pt) const;

	// The area under the mouse pointer. off_bar when the pointer isn't on the bar or something
	// covers it.
	area pointer_area() const;

private:
	enum class drag { none, seek, volume, speed };

	// The speed slider goes from 0 to speed_range in hundredths, and on past it when dragged past its
	// end. It has a notch at each multiple of speed_notch.
	static constexpr double speed_range = 3;
	static constexpr double speed_notch = 0.5;

	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	static LRESULT CALLBACK speed_box_proc(HWND box, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref);
	void update_layout();
	void update_font();
	void update_themes();
	void close_themes();
	double seek_time_at(int x) const;
	float volume_at(int x, bool beyond_full) const;
	void set_volume(float volume);
	double speed_at(int x, bool beyond_end) const;
	int speed_lap(double speed, int& thumb_x) const;
	void set_speed(double speed);
	void apply_speed_box();
	void show_speed();
	void drag_to(int x, bool done);
	int drag_past_end(const RECT& r, int x);
	void lock_pointer(bool lock);
	void set_hot(int button);
	void press(int button);
	bool button_enabled(part button) const;

	// control_bar_paint.cpp
	void paint(HDC dc, const RECT& client);
	void paint_button(HDC dc, int button);
	void paint_seek_bar(HDC dc, double shown_time);
	void paint_slider(HDC dc, const RECT& rect, int thumb_x, int lap, bool pressed);
	void paint_volume(HDC dc);

	HWND m_hwnd = nullptr;
	callbacks m_cb;
	state m_state;
	palette m_colors = make_palette(false);
	HFONT m_font = nullptr;
	HFONT m_small_font = nullptr; // for the volume percent
	ULONG_PTR m_gdiplus = 0;      // GDI+ draws the icons and the volume meter with smooth edges
	HTHEME m_button_theme = nullptr;
	HTHEME m_trackbar_theme = nullptr;

	RECT m_buttons[int(part::mute) + 1] = {}; // in the order of part
	RECT m_elapsed_rect = {};
	RECT m_seek_rect = {};
	RECT m_duration_rect = {};
	RECT m_volume_rect = {};
	RECT m_speed_rect = {};
	RECT m_speed_unit_rect = {}; // the times sign after the speed box
	HWND m_speed_box = nullptr;
	window_theme m_theme; // colors the speed box

	int m_hot = -1;     // the button under the pointer
	int m_pressed = -1; // the button the left mouse button went down on
	drag m_drag = drag::none;
	double m_drag_time = 0;
	int m_drag_x = 0; // where a volume or speed drag has got to, beyond the pointer while it is locked
	bool m_pointer_locked = false;
};

}
