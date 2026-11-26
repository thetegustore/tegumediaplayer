#include "ffmpeg/preload.hpp"

#include "ffmpeg_dlls.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <windows.h>
#include <delayimp.h>

#include <mutex>
#include <string>

namespace tegu {

namespace {

// Runs on whichever thread first needs a missing or mismatched FFmpeg DLL. It tells the user which
// DLL and ends the process. Threads that fail after it wait here until the process ends.
FARPROC WINAPI ffmpeg_load_failed(unsigned notification, PDelayLoadInfo info) {
	if (notification != dliFailLoadLib && notification != dliFailGetProc)
		return nullptr;

	static std::mutex reporting;
	reporting.lock();
	std::wstring dll = from_utf8(info->szDll);
	std::wstring text = format_ui_string(notification == dliFailLoadLib ? str::ffmpeg_preload::cant_load : str::ffmpeg_preload::wrong_version, dll);
	MessageBoxW(nullptr, text.c_str(), ui_string(str::common::app_name).data(), MB_OK | MB_ICONERROR);
	ExitProcess(1);
}

}

ffmpeg_preload::ffmpeg_preload() {
	m_thread = std::thread([] {
		for (const char* dll : ffmpeg_dlls)
			__HrLoadAllImportsForDll(dll);
	});
}

ffmpeg_preload::~ffmpeg_preload() {
	m_thread.join();
}

}

extern "C" const PfnDliHook __pfnDliFailureHook2 = tegu::ffmpeg_load_failed;
