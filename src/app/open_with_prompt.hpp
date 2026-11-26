#pragma once

#include "app/theme/window_theme.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>

namespace tegu {

// The window that asks which handler should open a file, when more than one claims it, as Windows
// asks which app opens a type of file. It lists the handlers with the first one chosen. Just once
// opens the file with the chosen one, Always also remembers it for files like this, and Cancel or
// Escape opens nothing. Like the options window, it gets its keys through IsDialogMessage.
class open_with_prompt {
public:
	struct handler {
		std::string id;
		std::wstring name;
	};

	struct answer {
		std::string handler;
		bool always = false;
	};

	// Children other than the IDOK button, which is Just once, and IDCANCEL
	enum control_id : int {
		list_id = 100,
		always_id = 101,
	};

	open_with_prompt() = default;
	~open_with_prompt();

	open_with_prompt(const open_with_prompt&) = delete;
	open_with_prompt& operator=(const open_with_prompt&) = delete;

	// Makes the window, hidden, over the owner. The callback runs once the user answers or cancels,
	// before the window goes, and may destroy the open_with_prompt.
	bool create(HINSTANCE instance, HWND owner, const std::wstring& file_name, std::vector<handler> handlers, std::function<void(std::optional<answer>)> answered);

	HWND hwnd() const { return m_hwnd; }

	void show();
	void apply_theme(bool dark) { m_theme.apply(m_hwnd, dark); }

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
	void finish(std::optional<answer> result);
	void update_fonts();
	void layout();

	HWND m_hwnd = nullptr;
	HWND m_heading = nullptr;
	HWND m_file = nullptr;
	HWND m_list = nullptr;
	HWND m_always = nullptr;
	HWND m_once = nullptr;
	HWND m_cancel = nullptr;
	HFONT m_font = nullptr;
	HFONT m_heading_font = nullptr;

	std::vector<handler> m_handlers;
	std::function<void(std::optional<answer>)> m_answered;
	window_theme m_theme;
};

// Asks with an open_with_prompt and waits for the answer, with the owner disabled meanwhile. Returns
// nothing when the user cancels.
std::optional<open_with_prompt::answer> ask_open_with(HINSTANCE instance, HWND owner, const std::wstring& file_name, std::vector<open_with_prompt::handler> handlers, bool dark);

}
