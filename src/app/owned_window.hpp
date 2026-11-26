#pragma once

#include <windows.h>

namespace tegu {

// Windows that belong to the main window, such as the options window: a caption with a close box,
// a fixed size unless they ask to be resizable, and Tab moving between their controls through
// IsDialogMessage.

// Registers a class for such windows, with the background of dialogs.
void register_owned_window_class(HINSTANCE instance, const wchar_t* class_name, WNDPROC proc);

// Makes such a window, hidden and centered on the owner. The client area has the given size at
// 96 DPI, scaled to the owner's DPI. The class must be registered, and self arrives as the
// creation parameter. A resizable window also gets a maximize box.
HWND create_owned_window(HINSTANCE instance, HWND owner, const wchar_t* class_name, const wchar_t* title, SIZE client, void* self, bool resizable = false);

// Shows the window in front of its owner, with the keyboard on the control.
void show_owned_window(HWND window, HWND focus);

}
