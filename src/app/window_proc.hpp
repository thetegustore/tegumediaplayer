#pragma once

#include <windows.h>

namespace tegu {

// A window procedure that forwards each message to a member function of the object passed as the
// creation parameter of CreateWindowEx. Messages before WM_NCCREATE go to DefWindowProc.
template <class T, LRESULT (T::*handler)(HWND, UINT, WPARAM, LPARAM)>
LRESULT CALLBACK member_window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (msg == WM_NCCREATE)
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
	auto* self = reinterpret_cast<T*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	return self ? (self->*handler)(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

// Pixels at the window's DPI for a size given at 96 DPI
inline int dpi_scale(HWND window, int pixels) {
	return MulDiv(pixels, int(GetDpiForWindow(window)), 96);
}

// Moves the window to the rectangle WM_DPICHANGED suggests in its lParam.
inline void move_to_dpi_rect(HWND window, LPARAM lp) {
	const auto* r = reinterpret_cast<const RECT*>(lp);
	SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
}

}
