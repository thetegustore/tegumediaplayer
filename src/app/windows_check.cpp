#include "app/windows_check.hpp"

#include <windows.h>

#include <cwchar>

namespace tegu {

bool running_on_wine_or_reactos() {
	// Wine's ntdll exports its version, and Windows' doesn't
	if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"); ntdll && GetProcAddress(ntdll, "wine_get_version"))
		return true;

	// ReactOS keeps its own settings key and names itself as the product
	HKEY key = nullptr;
	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ReactOS", 0, KEY_READ, &key) == ERROR_SUCCESS) {
		RegCloseKey(key);
		return true;
	}
	wchar_t product[256] = {};
	DWORD size = sizeof(product);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName", RRF_RT_REG_SZ, nullptr, product, &size) == ERROR_SUCCESS)
		return std::wcsstr(product, L"ReactOS") != nullptr;
	return false;
}

}
