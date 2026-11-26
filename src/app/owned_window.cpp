#include "app/owned_window.hpp"

namespace tegu {

namespace {

constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
constexpr DWORD ex_style = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;

}

void register_owned_window_class(HINSTANCE instance, const wchar_t* class_name, WNDPROC proc) {
	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = proc;
	wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
	wc.lpszClassName = class_name;
	RegisterClassExW(&wc);
}

HWND create_owned_window(HINSTANCE instance, HWND owner, const wchar_t* class_name, const wchar_t* title, SIZE client, void* self, bool resizable) {
	DWORD window_style = resizable ? style | WS_THICKFRAME | WS_MAXIMIZEBOX : style;
	UINT dpi = GetDpiForWindow(owner);
	RECT rc = {0, 0, MulDiv(client.cx, int(dpi), 96), MulDiv(client.cy, int(dpi), 96)};
	AdjustWindowRectExForDpi(&rc, window_style, FALSE, ex_style, dpi);
	RECT owner_rect;
	GetWindowRect(owner, &owner_rect);
	int width = rc.right - rc.left;
	int height = rc.bottom - rc.top;
	int x = (owner_rect.left + owner_rect.right - width) / 2;
	int y = (owner_rect.top + owner_rect.bottom - height) / 2;
	return CreateWindowExW(ex_style, class_name, title, window_style, x, y, width, height, owner, nullptr, instance, self);
}

void show_owned_window(HWND window, HWND focus) {
	ShowWindow(window, SW_SHOW);
	SetForegroundWindow(window);
	SetFocus(focus);
}

}
