#include "app/theme/dark_mode.hpp"

#include <dwmapi.h>

#include <cwchar>

namespace tegu {

namespace {

// uxtheme.dll exports these only by ordinal. They take these meanings from Windows 10 version 1903.
enum class preferred_app_mode { default_mode, allow_dark, force_dark, force_light };
using set_preferred_app_mode_fn = preferred_app_mode(WINAPI*)(preferred_app_mode);
using flush_menu_themes_fn = void(WINAPI*)();
constexpr WORD set_preferred_app_mode_ordinal = 135;
constexpr WORD flush_menu_themes_ordinal = 136;
constexpr DWORD first_build_with_app_modes = 18362;

DWORD windows_build() {
	using rtl_get_version_fn = LONG(WINAPI*)(OSVERSIONINFOW*);
	OSVERSIONINFOW info = {sizeof(info)};
	auto get_version = reinterpret_cast<rtl_get_version_fn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
	return get_version && get_version(&info) == 0 ? info.dwBuildNumber : 0;
}

}

bool system_uses_dark_mode() {
	HIGHCONTRASTW contrast = {sizeof(contrast)};
	if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON))
		return false;
	DWORD light = 1;
	DWORD size = sizeof(light);
	if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS)
		return false;
	return light == 0;
}

bool is_color_change(UINT msg, LPARAM lp) {
	if (msg == WM_SYSCOLORCHANGE)
		return true;
	auto* area = reinterpret_cast<const wchar_t*>(lp);
	return msg == WM_SETTINGCHANGE && area && std::wcscmp(area, L"ImmersiveColorSet") == 0;
}

void set_menu_color_mode(bool dark) {
	static const HMODULE uxtheme = windows_build() >= first_build_with_app_modes ? LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) : nullptr;
	if (!uxtheme)
		return;
	auto set_mode = reinterpret_cast<set_preferred_app_mode_fn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(set_preferred_app_mode_ordinal)));
	auto flush = reinterpret_cast<flush_menu_themes_fn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(flush_menu_themes_ordinal)));
	if (set_mode)
		set_mode(dark ? preferred_app_mode::force_dark : preferred_app_mode::force_light);
	if (flush)
		flush();
}

void set_dark_title_bar(HWND window, bool dark) {
	BOOL value = dark;
	DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value));
}

}
