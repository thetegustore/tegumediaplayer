#pragma once

#include "app/about/third_party.hpp"
#include "app/theme/window_theme.hpp"

#include <functional>
#include <vector>

#include <windows.h>

namespace tegu {

// The window that names the player and its version, and lists the libraries it ships with beside
// the license text of the chosen one. Like the options window, it doesn't block its owner and gets
// its keys through IsDialogMessage.
class about_window {
public:
	// Children other than the IDOK button, which closes the window
	enum control_id : int {
		version_id = 100,
		library_list_id = 101,
		license_text_id = 102,
	};

	about_window() = default;
	~about_window();

	about_window(const about_window&) = delete;
	about_window& operator=(const about_window&) = delete;

	// Makes the window, hidden, over the owner. The callback runs when the user closes it, and may
	// destroy the about_window.
	bool create(HINSTANCE instance, HWND owner, std::function<void()> closed);

	HWND hwnd() const { return m_hwnd; }

	// Shows the window in front of its owner, with the keyboard on it.
	void show();

	// Shows the window in the dark or the light color mode. It starts light.
	void apply_theme(bool dark) { m_theme.apply(m_hwnd, dark); }

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	void select_library(size_t index);
	void update_fonts();
	void layout();

	// Sets the window's width so the license texts' lines fit the license box unwrapped, as far as
	// the monitor allows
	void fit_to_licenses();

	void paint(HDC dc);

	HINSTANCE m_instance = nullptr;
	HWND m_hwnd = nullptr;
	HWND m_name = nullptr;
	HWND m_version = nullptr;
	HWND m_list_label = nullptr;
	HWND m_list = nullptr;
	HWND m_license = nullptr;
	HWND m_close = nullptr;
	HFONT m_font = nullptr;
	HFONT m_name_font = nullptr;
	HFONT m_license_font = nullptr;
	HICON m_icon = nullptr;

	std::vector<third_party_library> m_libraries;
	window_theme m_theme;
	std::function<void()> m_closed;
};

}
