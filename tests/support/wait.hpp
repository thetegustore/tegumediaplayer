#pragma once

#include <windows.h>

#include <functional>

namespace tegu::test {

// Waits until done() holds and returns whether it did. What a test waits for takes as long as the
// machine needs, such as while other tests run, so the wait gives up only after a time that only a
// hang reaches.
inline bool wait_until(const std::function<bool()>& done) {
	ULONGLONG give_up = GetTickCount64() + 60000;
	while (GetTickCount64() < give_up) {
		if (done())
			return true;
		Sleep(10);
	}
	return done();
}

}
