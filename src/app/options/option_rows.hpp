#pragma once

#include "settings/settings.hpp"
#include "util/ui_string.hpp"

#include <cstddef>
#include <deque>
#include <string>
#include <vector>

#include <windows.h>

namespace tegu {

// A value of a choice with the name its drop-down list shows for it
template <class T>
struct choice_item {
	T value;
	string_id name;
};

// The controls of an options page, a row each from the top of the page, with the labels in one
// column and the controls in the next. Rows can be grouped under headings.
class option_rows {
public:
	option_rows() = default;
	~option_rows();

	option_rows(const option_rows&) = delete;
	option_rows& operator=(const option_rows&) = delete;

	// Rows go on the window as hidden children
	void create(HWND window);

	// The rows that take help text show a question mark after their control, which shows the text
	// when the pointer rests on it.

	// A check box that spans both columns
	HWND add_check(const wchar_t* text, const wchar_t* help = nullptr);

	// A drop-down list of the names, in order
	HWND add_choice(const wchar_t* label, const std::vector<std::wstring>& names, const wchar_t* help = nullptr);

	// A drop-down list of the names whose box also takes text the user types
	HWND add_editable_choice(const wchar_t* label, const std::vector<std::wstring>& names, const wchar_t* help = nullptr);

	// A box for a whole number in the range, with arrows beside it and the unit after it. Returns the
	// arrows, which number() and set_number() take.
	HWND add_number(const wchar_t* label, int_range range, const wchar_t* unit, const wchar_t* help = nullptr);

	// A box for a number with decimals, with arrows beside it. The arrows change nothing themselves,
	// and the page steps the number when they send UDN_DELTAPOS. Returns the box.
	HWND add_decimal(const wchar_t* label, const wchar_t* help = nullptr);

	// A box for a line of text
	HWND add_text(const wchar_t* label, const wchar_t* help = nullptr);

	// A box for a path, with a Browse button after it. Returns the box, and sets the button.
	HWND add_path(const wchar_t* label, HWND& browse, const wchar_t* help = nullptr);

	// A heading over the rows after it, which are indented under it until the next heading or
	// end_group()
	void add_heading(const wchar_t* text);
	void end_group();

	// Text across the row, on as many lines as it needs
	void add_note(const wchar_t* text);

	// Places the rows from the top of the area down. Returns the bottom of the last row.
	int layout(const RECT& area, HFONT font);
	void show(bool visible);

	// Grays out the row of the control, its label and unit included, or makes it usable again. The
	// control is the handle the add function returned.
	void enable(HWND control, bool enabled);

private:
	struct row {
		HWND label = nullptr;
		HWND control = nullptr;
		HWND arrows = nullptr;
		HWND after = nullptr;  // a unit
		HWND help = nullptr;   // the question mark
		HWND button = nullptr; // a path's Browse button
		bool wide = false;     // a box that fills the row up to its button
		bool box = false;      // a text box that doesn't fill the row, which leaves room for its help
		bool text = false;     // the control is text that wraps
		bool heading = false;
		int indent = 0;        // levels, 1 in a group
	};

	HWND child(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style = 0);
	void add_row(row r);
	HWND add_combo_box(const wchar_t* label, const std::vector<std::wstring>& names, const wchar_t* help, DWORD style);

	// Makes the question mark of the row and adds its tooltip, if there is help text
	void add_help(row& r, const wchar_t* help);

	HWND m_window = nullptr;
	std::vector<row> m_rows;
	int m_indent = 0; // of the rows added next
	HFONT m_heading_font = nullptr;
	HWND m_tooltip = nullptr;    // shows the help of each question mark
	std::deque<std::wstring> m_help_texts; // the tooltip points at these, so they must stay put
	HICON m_help_icon = nullptr; // the system's question mark, at the window's DPI
	int m_help_icon_size = 0;
};

bool checked(HWND check);
void set_checked(HWND check, bool on);

// The number in the box the arrows belong to, brought into their range
int number(HWND arrows);
void set_number(HWND arrows, int value);

// The index of the chosen item of a drop-down list, or -1 for none
int selected(HWND list);
void select(HWND list, int index);

template <class T, size_t N>
std::vector<std::wstring> choice_names(const choice_item<T> (&items)[N]) {
	std::vector<std::wstring> names;
	for (const choice_item<T>& item : items)
		names.push_back(std::wstring(ui_string(item.name)));
	return names;
}

template <class T, size_t N>
void select_value(HWND list, const choice_item<T> (&items)[N], T value) {
	for (size_t i = 0; i < N; i++) {
		if (items[i].value == value)
			select(list, int(i));
	}
}

// The first item's value when none is chosen
template <class T, size_t N>
T selected_value(HWND list, const choice_item<T> (&items)[N]) {
	int index = selected(list);
	return index >= 0 && size_t(index) < N ? items[index].value : items[0].value;
}

}
