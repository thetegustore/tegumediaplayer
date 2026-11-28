// The control bar's layout and mouse input. control_bar_paint.cpp draws it.

#include "app/control_bar.hpp"

#include "app/gdiplus.hpp"
#include "app/speed_steps.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "util/number_text.hpp"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>

namespace tegu {

namespace {

constexpr wchar_t class_name[] = L"tegu_control_bar";

// Sizes in pixels at 96 DPI
constexpr int padding = 6;
constexpr int seek_row_height = 20;
constexpr int button_row_top = 31;
constexpr int button_height = 25;
constexpr int play_width = 38;
constexpr int button_width = 32;
constexpr int button_gap = 2;
constexpr int group_gap = 10;
constexpr int volume_width = 84;
constexpr int speed_width = 72;
constexpr int speed_box_width = 48;
constexpr int speed_unit_width = 12;
constexpr int thumb_slack = 6;

// A notch takes the speed slider's thumb within this many pixels of it
constexpr int notch_snap = 3;

bool contains_x(const RECT& r, int x, int slack) {
	return x >= r.left - slack && x < r.right + slack;
}

}

control_bar::~control_bar() {
	close_themes();
	if (m_font)
		DeleteObject(m_font);
	if (m_small_font)
		DeleteObject(m_small_font);
	if (m_gdiplus)
		Gdiplus::GdiplusShutdown(m_gdiplus);
}

bool control_bar::create(HINSTANCE instance, HWND parent, callbacks cb) {
	m_cb = std::move(cb);
	Gdiplus::GdiplusStartupInput gdiplus_input;
	if (Gdiplus::GdiplusStartup(&m_gdiplus, &gdiplus_input, nullptr) != Gdiplus::Ok)
		m_gdiplus = 0;

	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = member_window_proc<control_bar, &control_bar::handle>;
	wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.lpszClassName = class_name;
	RegisterClassExW(&wc);

	m_hwnd = CreateWindowExW(0, class_name, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0, parent, nullptr, instance, this);
	if (!m_hwnd)
		return false;
	m_speed_box = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nullptr, WS_CHILD | WS_VISIBLE | ES_RIGHT | ES_AUTOHSCROLL, 0, 0, 0, 0, m_hwnd,
		reinterpret_cast<HMENU>(INT_PTR(speed_box_id)), instance, nullptr);
	SetWindowSubclass(m_speed_box, speed_box_proc, 0, reinterpret_cast<DWORD_PTR>(this));
	update_font();
	update_themes();
	update_layout();
	show_speed();
	return true;
}

int control_bar::height() const {
	return dpi_scale(m_hwnd, default_height);
}

void control_bar::set_state(const state& st) {
	state next = st;
	if (m_drag == drag::volume)
		next.volume = m_state.volume;
	if (m_drag == drag::speed)
		next.speed = m_state.speed;
	if (next == m_state)
		return;
	bool speed_changed = next.speed != m_state.speed;
	m_state = next;
	// The box keeps what the user is typing
	if (speed_changed && GetFocus() != m_speed_box)
		show_speed();
	InvalidateRect(m_hwnd, nullptr, FALSE);
}

void control_bar::set_dark(bool dark) {
	m_colors = make_palette(dark);
	m_theme.apply(m_hwnd, dark);
	// The bar's theme name picks the dark versions of the visual styles it opens
	SetWindowTheme(m_hwnd, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
	update_themes();
	InvalidateRect(m_hwnd, nullptr, FALSE);
}

void control_bar::dpi_changed() {
	update_font();
	update_themes();
	update_layout();
	InvalidateRect(m_hwnd, nullptr, FALSE);
}

void control_bar::update_font() {
	if (m_font)
		DeleteObject(m_font);
	if (m_small_font)
		DeleteObject(m_small_font);
	UINT dpi = GetDpiForWindow(m_hwnd);
	m_font = create_message_font(dpi);
	m_small_font = create_message_font(dpi, 85);
	if (m_speed_box)
		SendMessageW(m_speed_box, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
}

// Theme parts come in the sizes of the window's DPI
void control_bar::update_themes() {
	close_themes();
	UINT dpi = GetDpiForWindow(m_hwnd);
	m_button_theme = OpenThemeDataForDpi(m_hwnd, L"BUTTON", dpi);
	m_trackbar_theme = OpenThemeDataForDpi(m_hwnd, L"TRACKBAR", dpi);
}

void control_bar::close_themes() {
	for (HTHEME* theme : {&m_button_theme, &m_trackbar_theme}) {
		if (*theme)
			CloseThemeData(*theme);
		*theme = nullptr;
	}
}

void control_bar::update_layout() {
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };

	// Widest time text
	HDC dc = GetDC(m_hwnd);
	HGDIOBJ old_font = SelectObject(dc, m_font);
	SIZE text_size = {};
	GetTextExtentPoint32W(dc, L"-00:00:00", 9, &text_size);
	SelectObject(dc, old_font);
	ReleaseDC(m_hwnd, dc);

	// The seek bar between the elapsed time and the length
	int pad = px(padding);
	int seek_top = pad;
	int seek_bottom = seek_top + px(seek_row_height);
	m_elapsed_rect = {pad, seek_top, pad + text_size.cx, seek_bottom};
	m_duration_rect = {client.right - pad - text_size.cx, seek_top, client.right - pad, seek_bottom};
	m_seek_rect = {m_elapsed_rect.right + pad, seek_top, std::max(m_elapsed_rect.right + pad, m_duration_rect.left - pad), seek_bottom};

	// Play with the previous and next items, then fullscreen, repeat, shuffle and the playlist, on the
	// left of the row below, and mute and the volume meter on its right
	int top = px(button_row_top);
	int bottom = top + px(button_height);
	int x = pad;
	m_buttons[int(part::play)] = {x, top, x + px(play_width), bottom};
	x += px(play_width) + px(button_gap);
	for (part p : {part::previous, part::next}) {
		m_buttons[int(p)] = {x, top, x + px(button_width), bottom};
		x += px(button_width) + px(button_gap);
	}
	x += px(group_gap) - px(button_gap);
	for (part p : {part::fullscreen, part::repeat, part::shuffle, part::playlist}) {
		m_buttons[int(p)] = {x, top, x + px(button_width), bottom};
		x += px(button_width) + px(button_gap);
	}

	// The speed slider after them, then its box and the times sign
	x += px(group_gap) - px(button_gap);
	m_speed_rect = {x, top, x + px(speed_width), bottom};
	x += px(speed_width) + px(group_gap);
	if (m_speed_box)
		SetWindowPos(m_speed_box, nullptr, x, top, px(speed_box_width), bottom - top, SWP_NOZORDER | SWP_NOACTIVATE);
	x += px(speed_box_width) + px(button_gap);
	m_speed_unit_rect = {x, top, x + px(speed_unit_width), bottom};

	m_volume_rect = {client.right - pad - px(volume_width), top, client.right - pad, bottom};
	m_buttons[int(part::mute)] = {m_volume_rect.left - px(group_gap) - px(button_width), top, m_volume_rect.left - px(group_gap), bottom};
}

RECT control_bar::part_rect(part p) const {
	switch (p) {
	case part::volume:
		return m_volume_rect;
	case part::seek:
		return m_seek_rect;
	case part::elapsed:
		return m_elapsed_rect;
	case part::duration:
		return m_duration_rect;
	case part::speed:
		return m_speed_rect;
	default:
		return m_buttons[int(p)];
	}
}

double control_bar::seek_time_at(int x) const {
	int width = std::max(1L, m_seek_rect.right - m_seek_rect.left);
	double fraction = std::clamp(double(x - m_seek_rect.left) / width, 0.0, 1.0);
	return fraction * m_state.duration;
}

// Past the right end of the meter the volume goes on above 100% at the same scale, when allowed
float control_bar::volume_at(int x, bool beyond_full) const {
	int width = std::max(1L, m_volume_rect.right - m_volume_rect.left);
	float volume = std::max(float(x - m_volume_rect.left) / float(width), 0.0f);
	return beyond_full ? volume : std::min(volume, 1.0f);
}

void control_bar::set_volume(float volume) {
	m_state.volume = volume;
	if (m_cb.volume)
		m_cb.volume(volume);
	InvalidateRect(m_hwnd, nullptr, FALSE);
}

// Past the right end of the slider the speed goes on above its range at the same scale, when
// allowed. Near a notch, the speed is the notch's.
double control_bar::speed_at(int x, bool beyond_end) const {
	double width = std::max(1L, m_speed_rect.right - m_speed_rect.left);
	double offset = std::max(double(x - m_speed_rect.left), 0.0);
	if (!beyond_end)
		offset = std::min(offset, width);
	double notch_width = width * speed_notch / speed_range;
	double notch = std::round(offset / notch_width) * notch_width;
	if (std::fabs(offset - notch) <= dpi_scale(m_hwnd, notch_snap))
		offset = notch;
	double speed = std::round(offset / width * speed_range * 100) / 100;
	return std::max(speed, slowest_stepped_speed);
}

// Each time through the slider's range, the slider fills again over the full one before. Returns
// which time it is, from 0, and the thumb's place for the speed.
int control_bar::speed_lap(double speed, int& thumb_x) const {
	int lap = std::max(0, int(std::ceil(speed / speed_range)) - 1);
	double fraction = speed / speed_range - lap;
	thumb_x = m_speed_rect.left + int(std::lround(fraction * (m_speed_rect.right - m_speed_rect.left)));
	return lap;
}

void control_bar::set_speed(double speed) {
	m_state.speed = speed;
	show_speed();
	if (m_cb.speed)
		m_cb.speed(speed);
	InvalidateRect(m_hwnd, nullptr, FALSE);
}

// The box's text as the speed when it is one, and else the speed the box showed again
void control_bar::apply_speed_box() {
	wchar_t text[64] = {};
	GetWindowTextW(m_speed_box, text, int(std::size(text)));
	std::optional<double> speed = parse_editable_number(text);
	if (speed && *speed > 0 && *speed != m_state.speed)
		set_speed(*speed);
	else
		show_speed();
}

void control_bar::show_speed() {
	SetWindowTextW(m_speed_box, editable_number_text(m_state.speed).c_str());
}

// Enter and Escape in the box hand the keyboard back to the window under the bar, which takes the
// player's keys
LRESULT CALLBACK control_bar::speed_box_proc(HWND box, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
	auto* bar = reinterpret_cast<control_bar*>(ref);
	switch (msg) {
	case WM_KEYDOWN:
		if (wp == VK_RETURN || wp == VK_ESCAPE) {
			if (wp == VK_RETURN)
				bar->apply_speed_box();
			else
				bar->show_speed();
			SetFocus(GetParent(bar->m_hwnd));
			return 0;
		}
		break;
	case WM_CHAR:
		// Edit boxes beep at these
		if (wp == L'\r' || wp == 0x1B)
			return 0;
		break;
	case WM_NCDESTROY:
		RemoveWindowSubclass(box, speed_box_proc, id);
		break;
	}
	return DefSubclassProc(box, msg, wp, lp);
}

void control_bar::drag_to(int x, bool done) {
	if (m_drag == drag::seek) {
		m_drag_time = seek_time_at(x);
		if (m_cb.seek)
			m_cb.seek(m_drag_time, done);
		InvalidateRect(m_hwnd, nullptr, FALSE);
	} else if (m_drag == drag::volume) {
		set_volume(volume_at(drag_past_end(m_volume_rect, x), true));
	} else if (m_drag == drag::speed) {
		double speed = speed_at(drag_past_end(m_speed_rect, x), true);
		if (speed != m_state.speed)
			set_speed(speed);
	}
}

// Past the right end of the part, the pointer hides and stays at that end while its moves carry the
// drag on, so the edge of the screen doesn't stop it. Back on the part, the pointer shows where the
// drag is. Returns where the drag has got to.
int control_bar::drag_past_end(const RECT& r, int x) {
	int end = r.right;
	m_drag_x = m_pointer_locked ? m_drag_x + (x - end) : x;

	auto move_pointer = [&](int to) {
		POINT pt = {to, (r.top + r.bottom) / 2};
		ClientToScreen(m_hwnd, &pt);
		SetCursorPos(pt.x, pt.y);
	};

	// A hidden bar leaves the pointer alone
	bool past_end = m_drag_x > end;
	if (past_end != m_pointer_locked && IsWindowVisible(m_hwnd)) {
		lock_pointer(past_end);
		if (!past_end)
			move_pointer(m_drag_x);
	}
	if (m_pointer_locked)
		move_pointer(end);
	return m_drag_x;
}

void control_bar::lock_pointer(bool lock) {
	if (lock == m_pointer_locked)
		return;
	m_pointer_locked = lock;
	// The bar holds the mouse capture, so Windows doesn't set the cursor again until it ends
	SetCursor(lock ? nullptr : LoadCursorW(nullptr, IDC_ARROW));
}

// The sliders reach a little past their ends, so the thumb at an end is easy to take
control_bar::area control_bar::area_at(POINT pt) const {
	auto in_row = [&](const RECT& r, int slack) { return pt.y >= r.top && pt.y < r.bottom && contains_x(r, pt.x, slack); };
	if (in_row(m_seek_rect, dpi_scale(m_hwnd, thumb_slack)))
		return area::seek;
	if (in_row(m_volume_rect, dpi_scale(m_hwnd, padding) / 2))
		return area::volume;
	if (in_row(m_speed_rect, dpi_scale(m_hwnd, thumb_slack)))
		return area::speed;
	return area::blank;
}

control_bar::area control_bar::pointer_area() const {
	POINT pt;
	if (!GetCursorPos(&pt))
		return area::off_bar;
	HWND under = WindowFromPoint(pt);
	if (under == m_speed_box)
		return area::speed;
	if (under != m_hwnd)
		return area::off_bar;
	ScreenToClient(m_hwnd, &pt);
	return area_at(pt);
}

void control_bar::set_hot(int button) {
	if (button == m_hot)
		return;
	m_hot = button;
	InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool control_bar::button_enabled(part button) const {
	switch (button) {
	case part::play:
		return m_state.has_media || m_state.has_items;
	case part::previous:
		return m_state.has_previous;
	case part::next:
		return m_state.has_next;
	default:
		return true;
	}
}

// A button acts when the mouse button comes up on it after going down on it
void control_bar::press(int button) {
	if (!button_enabled(part(button)))
		return;
	const std::function<void()>* action = nullptr;
	switch (part(button)) {
	case part::play:
		action = &m_cb.toggle_pause;
		break;
	case part::previous:
		action = &m_cb.previous_item;
		break;
	case part::next:
		action = &m_cb.next_item;
		break;
	case part::fullscreen:
		action = &m_cb.toggle_fullscreen;
		break;
	case part::repeat:
		action = &m_cb.cycle_repeat;
		break;
	case part::shuffle:
		action = &m_cb.toggle_shuffle;
		break;
	case part::playlist:
		action = &m_cb.toggle_playlist;
		break;
	case part::mute:
		action = &m_cb.toggle_mute;
		break;
	default:
		break;
	}
	if (action && *action)
		(*action)();
}

LRESULT control_bar::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	auto button_at = [&](POINT pt) {
		for (int i = 0; i < int(std::size(m_buttons)); i++) {
			if (PtInRect(&m_buttons[i], pt))
				return i;
		}
		return -1;
	};

	switch (msg) {
	case WM_NCCREATE:
		// Layout during creation already needs the handle
		m_hwnd = hwnd;
		break;

	case WM_SIZE:
		update_layout();
		return 0;

	case WM_THEMECHANGED:
		update_themes();
		InvalidateRect(m_hwnd, nullptr, FALSE);
		return 0;

	case WM_ERASEBKGND:
		return 1;

	case WM_CTLCOLOREDIT: {
		LRESULT result = 0;
		if (m_theme.handle(hwnd, msg, wp, lp, result))
			return result;
		break;
	}

	case WM_COMMAND:
		if (LOWORD(wp) == speed_box_id && HIWORD(wp) == EN_KILLFOCUS) {
			apply_speed_box();
			return 0;
		}
		break;

	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(m_hwnd, &ps);
		RECT client;
		GetClientRect(m_hwnd, &client);

		// Draw into a bitmap first so the bar doesn't flicker
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bitmap = CreateCompatibleBitmap(dc, std::max(1L, client.right), std::max(1L, client.bottom));
		HGDIOBJ old_bitmap = SelectObject(mem, bitmap);
		paint(mem, client);
		BitBlt(dc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, old_bitmap);
		DeleteObject(bitmap);
		DeleteDC(mem);

		EndPaint(m_hwnd, &ps);
		return 0;
	}

	case WM_PRINTCLIENT: {
		RECT client;
		GetClientRect(m_hwnd, &client);
		paint(reinterpret_cast<HDC>(wp), client);
		return 0;
	}

	case WM_LBUTTONDOWN: {
		POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
		int x = pt.x;
		bool can_seek = m_state.has_media && !std::isnan(m_state.duration) && m_state.duration > 0;
		if (int button = button_at(pt); button >= 0) {
			m_pressed = button;
			SetCapture(m_hwnd);
			InvalidateRect(m_hwnd, nullptr, FALSE);
			return 0;
		}
		if (PtInRect(&m_duration_rect, pt) && m_state.has_media && m_cb.toggle_remaining_time) {
			m_cb.toggle_remaining_time();
			return 0;
		}
		area at = area_at(pt);
		if (at == area::seek && can_seek)
			m_drag = drag::seek;
		else if (at == area::volume)
			m_drag = drag::volume;
		else if (at == area::speed)
			m_drag = drag::speed;
		else
			break;
		SetCapture(m_hwnd);
		if (m_drag == drag::seek) {
			// Pressing only moves the handle, so a click makes one exact seek on release
			m_drag_time = seek_time_at(x);
			InvalidateRect(m_hwnd, nullptr, FALSE);
		} else if (m_drag == drag::speed) {
			// As with the volume, a press stays within the slider's range
			m_drag_x = x;
			if (double speed = speed_at(x, false); speed != m_state.speed)
				set_speed(speed);
		} else {
			// A press sets 0 to 100%, and only dragging past the end of the meter goes higher
			m_drag_x = x;
			set_volume(volume_at(x, false));
		}
		return 0;
	}

	case WM_MOUSEMOVE: {
		if (m_cb.mouse_activity)
			m_cb.mouse_activity();
		POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
		TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, m_hwnd, 0};
		TrackMouseEvent(&track);
		set_hot(button_at(pt));
		if (m_drag == drag::none)
			break;
		drag_to(pt.x, false);
		return 0;
	}

	case WM_MOUSELEAVE:
		set_hot(-1);
		return 0;

	case WM_LBUTTONUP: {
		POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
		if (m_pressed >= 0) {
			int button = m_pressed;
			m_pressed = -1;
			ReleaseCapture();
			InvalidateRect(m_hwnd, nullptr, FALSE);
			if (button_at(pt) == button)
				press(button);
			return 0;
		}
		if (m_drag == drag::none)
			break;
		drag_to(pt.x, true);
		m_drag = drag::none;
		lock_pointer(false);
		ReleaseCapture();
		return 0;
	}

	case WM_CAPTURECHANGED:
		// When something else takes the capture, a pressed button lets go without acting, and a drag
		// ends where it is
		if (m_pressed >= 0) {
			m_pressed = -1;
			InvalidateRect(m_hwnd, nullptr, FALSE);
			return 0;
		}
		if (m_drag == drag::none)
			break;
		if (m_drag == drag::seek && m_cb.seek)
			m_cb.seek(m_drag_time, true);
		m_drag = drag::none;
		lock_pointer(false);
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

}
