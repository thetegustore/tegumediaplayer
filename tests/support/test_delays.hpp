#pragma once

#include <windows.h>

#include <atomic>
#include <cwchar>
#include <iterator>

// Delays that make the tests' plugin processes as slow as a busy machine makes them, so the tests can
// be checked against a slow machine without loading it. Each is off unless its environment variable
// holds a time in milliseconds:
//   TEGU_TEST_START_DELAY_MS  a plugin process waits that long before it serves
//   TEGU_TEST_PAUSE_MS        the test plugin and the test visualizer stop that long once a second
// while they decode or draw, as a process the system doesn't run for a moment

namespace tegu::test {

// The milliseconds the environment variable holds, or 0
inline DWORD delay_from_environment(const wchar_t* name) {
	wchar_t text[16] = {};
	DWORD length = GetEnvironmentVariableW(name, text, DWORD(std::size(text)));
	return length > 0 && length < std::size(text) ? DWORD(std::wcstoul(text, nullptr, 10)) : 0;
}

inline DWORD start_delay_ms() {
	static const DWORD ms = delay_from_environment(L"TEGU_TEST_START_DELAY_MS");
	return ms;
}

// Stops for the pause when a second has passed since the process last stopped. The places that decode
// or draw call it each time.
inline void pause_now_and_then() {
	static const DWORD ms = delay_from_environment(L"TEGU_TEST_PAUSE_MS");
	static std::atomic<ULONGLONG> last = GetTickCount64();
	if (ms == 0)
		return;
	ULONGLONG now = GetTickCount64();
	ULONGLONG then = last;
	if (now - then >= 1000 && last.compare_exchange_strong(then, now)) {
		Sleep(ms);
		last = GetTickCount64();
	}
}

}
