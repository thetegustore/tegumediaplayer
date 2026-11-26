#include "app/main_window.hpp"
#include "app/windows_check.hpp"
#include "ffmpeg/preload.hpp"
#include "plugins/plugin_host.hpp"
#include "plugins/plugin_protocol.hpp"
#include "ui_strings.hpp"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <cwchar>
#include <filesystem>
#include <string>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
	// The player runs its plugins in copies of itself, which need none of the rest
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv && argc >= 2 && std::wcscmp(argv[1], tegu::plugin_host_argument) == 0) {
		int result = tegu::run_plugin_host(argc - 2, argv + 2);
		LocalFree(argv);
		return result;
	}
	std::wstring path = argv && argc > 1 ? argv[1] : L"";
	if (argv)
		LocalFree(argv);

	if (tegu::running_on_wine_or_reactos()) {
		MessageBoxW(nullptr, tegu::ui_string(tegu::str::startup::wine_or_reactos).data(), tegu::ui_string(tegu::str::common::app_name).data(), MB_OK | MB_ICONERROR);
		return 1;
	}

	tegu::ffmpeg_preload preload;
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
		return 1;
	INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_STANDARD_CLASSES};
	InitCommonControlsEx(&controls);

	int result = 0;
	{
		tegu::main_window window(instance);
		if (window.send_to_running_player(path)) {
			CoUninitialize();
			return 0;
		}
		if (!window.create(show_command))
			return 1;
		if (!path.empty())
			window.open({std::filesystem::path(path)});

		MSG msg;
		while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
			if (window.route_dialog_message(msg))
				continue;
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
		result = int(msg.wParam);
	}

	CoUninitialize();
	return result;
}
