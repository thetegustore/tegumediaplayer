// The common tags of the file in a form, with its cover art

#include "app/media_info/info_tabs.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "app/window_text.hpp"
#include "resource.h"
#include "ui_strings.hpp"
#include "util/line_ends.hpp"

#include <algorithm>
#include <array>
#include <cwctype>
#include <initializer_list>
#include <optional>
#include <string_view>

namespace tegu {

namespace {

// Sizes in pixels at 96 DPI
constexpr int label_height = 18;
constexpr int field_height = 23;
constexpr int row_gap = 6;
constexpr int column_gap = 12;
constexpr int right_width = 150;
constexpr int slash_width = 16;

// A tag's name without case, spaces and underscores, so the names that formats and plugins give the
// same tag compare equal, such as "TRACKNUMBER" and "Track number"
std::wstring tag_key(std::wstring_view name) {
	std::wstring key;
	for (wchar_t c : name) {
		if (c != L' ' && c != L'_')
			key += wchar_t(std::towlower(c));
	}
	return key;
}

// The first of the tags the file has, by their names in order of preference
std::wstring tag(const media_info& info, std::initializer_list<const wchar_t*> names) {
	for (const wchar_t* name : names) {
		std::wstring key = tag_key(name);
		for (const info_field& f : info.tags) {
			if (tag_key(f.name) == key && !f.value.empty())
				return f.value;
		}
	}
	return {};
}

class general_tab final : public info_tab {
public:
	~general_tab() override {
		if (m_label_font)
			DeleteObject(m_label_font);
		if (m_cover_bitmap)
			DeleteObject(m_cover_bitmap);
	}

	info_tab_id id() const override { return info_tab_id::general; }
	std::wstring_view title() const override { return ui_string(str::general_tab::title); }

	void create(HWND window) override {
		m_window = window;
		HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
		auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style, int id) {
			HWND c = CreateWindowExW(ex_style, cls, text, WS_CHILD | style, 0, 0, 0, 0, window, reinterpret_cast<HMENU>(intptr_t(id)), instance, nullptr);
			m_controls.push_back(c);
			return c;
		};

		namespace s = str::general_tab;
		std::optional<string_id> labels[] = {s::title_label, s::artist_label, s::album_label, s::date_label, s::genre_label, s::track_number_label, std::nullopt, s::publisher_label, s::language_label, s::copyright_label, s::encoded_by_label, s::comments_label};
		for (size_t i = 0; i < field_count; i++) {
			int id = title_field_id + int(i);
			m_labels[i] = labels[i] ? child(L"STATIC", ui_string(*labels[i]).data(), SS_LEFT | SS_NOPREFIX, 0, 0) : nullptr;
			DWORD style = WS_TABSTOP | ES_READONLY | (id == comments_field_id ? ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL : ES_AUTOHSCROLL);
			m_fields[i] = child(L"EDIT", nullptr, style, WS_EX_CLIENTEDGE, id);
		}
		m_slash = child(L"STATIC", L"/", SS_CENTER | SS_NOPREFIX, 0, 0);
		m_cover = child(L"STATIC", nullptr, SS_BITMAP | SS_CENTERIMAGE, WS_EX_CLIENTEDGE, cover_art_id);
	}

	void layout(const RECT& area, HFONT font) override {
		UINT dpi = GetDpiForWindow(m_window);
		if (dpi != m_label_dpi) {
			if (m_label_font)
				DeleteObject(m_label_font);
			m_label_font = create_message_font(dpi, 100, FW_SEMIBOLD);
			m_label_dpi = dpi;
		}
		for (HWND c : m_controls)
			SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
		for (HWND label : m_labels) {
			if (label)
				SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(m_label_font), TRUE);
		}

		auto px = [&](int pixels) { return dpi_scale(m_window, pixels); };
		auto place = [](HWND c, int x, int y, int w, int h) { SetWindowPos(c, nullptr, x, y, std::max(0, w), std::max(0, h), SWP_NOZORDER | SWP_NOACTIVATE); };
		int left = area.left;
		int right_left = int(area.right) - px(right_width);
		int left_width = right_left - px(column_gap) - left;
		int full_width = int(area.right) - left;
		int row = px(label_height) + px(field_height) + px(row_gap);

		// A label with its field below it, in a row and a column
		auto put = [&](int id, int row_index, int x, int width) {
			size_t i = size_t(id - title_field_id);
			int top = int(area.top) + row_index * row;
			if (m_labels[i])
				place(m_labels[i], x, top, width, px(label_height));
			place(m_fields[i], x, top + px(label_height), width, px(field_height));
		};

		// The title and artist across the whole width, then the left column beside the right one
		put(title_field_id, 0, left, full_width);
		put(artist_field_id, 1, left, full_width);
		put(album_field_id, 2, left, left_width);
		put(date_field_id, 2, right_left, px(right_width));
		put(genre_field_id, 3, left, left_width);
		int number_width = (px(right_width) - px(slash_width)) / 2;
		put(track_field_id, 3, right_left, px(right_width));
		place(m_fields[size_t(track_field_id - title_field_id)], right_left, int(area.top) + 3 * row + px(label_height), number_width, px(field_height));
		place(m_slash, right_left + number_width, int(area.top) + 3 * row + px(label_height) + px(3), px(slash_width), px(field_height));
		put(track_total_field_id, 3, right_left + number_width + px(slash_width), number_width);
		put(publisher_field_id, 4, left, left_width);
		put(language_field_id, 4, right_left, px(right_width));
		put(copyright_field_id, 5, left, left_width);
		put(encoded_by_field_id, 6, left, left_width);

		// The comments fill the rest of the left column, and the cover art sits beside them
		int comments_top = int(area.top) + 7 * row;
		size_t comments = size_t(comments_field_id - title_field_id);
		place(m_labels[comments], left, comments_top, left_width, px(label_height));
		place(m_fields[comments], left, comments_top + px(label_height), left_width, int(area.bottom) - comments_top - px(label_height));
		int cover_top = int(area.top) + 5 * row + px(label_height);
		int cover_height = std::min(px(right_width), int(area.bottom) - cover_top);
		place(m_cover, right_left, cover_top, px(right_width), cover_height);
		draw_cover();
	}

	void show(bool visible) override {
		for (HWND c : m_controls)
			ShowWindow(c, visible ? SW_SHOW : SW_HIDE);
	}

	HWND focus() const override { return m_fields[0]; }

	void refresh(const media_snapshot& now) override {
		bool new_file = now.info != m_info;
		m_info = now.info;

		std::wstring values[field_count];
		if (m_info) {
			const media_info& info = *m_info;
			std::wstring track = tag(info, {L"Track", L"Track number"});
			std::wstring total = tag(info, {L"Track total", L"Total tracks"});
			if (size_t slash = track.find(L'/'); slash != std::wstring::npos) {
				if (total.empty())
					total = track.substr(slash + 1);
				track.resize(slash);
			}
			values[0] = tag(info, {L"Title", L"Name"});
			values[1] = tag(info, {L"Artist", L"Album artist", L"Performer", L"Author"});
			values[2] = tag(info, {L"Album"});
			values[3] = tag(info, {L"Date", L"Year", L"Release date", L"Original date"});
			values[4] = tag(info, {L"Genre"});
			values[5] = track;
			values[6] = total;
			values[7] = tag(info, {L"Publisher", L"Label", L"Organization"});
			values[8] = tag(info, {L"Language"});
			values[9] = tag(info, {L"Copyright", L"License"});
			values[10] = tag(info, {L"Encoded by", L"Encoder", L"Encoding tool"});
			values[11] = with_crlf(tag(info, {L"Comment", L"Comments", L"Description", L"Synopsis"}));
		}
		for (size_t i = 0; i < field_count; i++)
			update_window_text(m_fields[i], values[i]);
		if (new_file)
			draw_cover();
	}

	void colors_changed(const palette& colors) override {
		m_cover_background = colors.field;
		draw_cover();
	}

private:
	static constexpr size_t field_count = size_t(comments_field_id - title_field_id + 1);

	// The cover art scaled to fit the box, or the player's icon when the file has none
	void draw_cover() {
		RECT r;
		GetClientRect(m_cover, &r);
		if (r.right <= 0 || r.bottom <= 0)
			return;
		HDC screen = GetDC(m_cover);
		HDC dc = CreateCompatibleDC(screen);
		HBITMAP bitmap = CreateCompatibleBitmap(screen, r.right, r.bottom);
		ReleaseDC(m_cover, screen);
		HGDIOBJ old = SelectObject(dc, bitmap);
		SetDCBrushColor(dc, m_cover_background);
		FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

		if (m_info && !m_info->cover.empty()) {
			const pixel_image& cover = m_info->cover;
			double scale = std::min(double(r.right) / cover.width, double(r.bottom) / cover.height);
			int w = std::max(1, int(cover.width * scale));
			int h = std::max(1, int(cover.height * scale));
			BITMAPINFO bi = {};
			bi.bmiHeader = {sizeof(BITMAPINFOHEADER), cover.width, -cover.height, 1, 32, BI_RGB};
			SetStretchBltMode(dc, HALFTONE);
			SetBrushOrgEx(dc, 0, 0, nullptr);
			StretchDIBits(dc, (r.right - w) / 2, (r.bottom - h) / 2, w, h, 0, 0, cover.width, cover.height, cover.pixels.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
		} else {
			int size = std::min(r.right, r.bottom) * 3 / 4;
			HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(m_window, GWLP_HINSTANCE));
			if (auto icon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, size, size, LR_DEFAULTCOLOR))) {
				DrawIconEx(dc, (r.right - size) / 2, (r.bottom - size) / 2, icon, size, size, 0, nullptr, DI_NORMAL);
				DestroyIcon(icon);
			}
		}

		SelectObject(dc, old);
		DeleteDC(dc);
		SendMessageW(m_cover, STM_SETIMAGE, IMAGE_BITMAP, reinterpret_cast<LPARAM>(bitmap));
		if (m_cover_bitmap)
			DeleteObject(m_cover_bitmap);
		m_cover_bitmap = bitmap;
	}

	HWND m_window = nullptr;
	std::vector<HWND> m_controls;
	std::array<HWND, field_count> m_labels = {};
	std::array<HWND, field_count> m_fields = {};
	HWND m_slash = nullptr;
	HWND m_cover = nullptr;
	HBITMAP m_cover_bitmap = nullptr; // the static control shows it but doesn't own it
	HFONT m_label_font = nullptr;
	UINT m_label_dpi = 0;
	COLORREF m_cover_background = GetSysColor(COLOR_WINDOW);

	std::shared_ptr<const media_info> m_info; // the file the fields and the cover art describe
};

}

std::unique_ptr<info_tab> make_general_tab() {
	return std::make_unique<general_tab>();
}

}
