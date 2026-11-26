// The Wine and ReactOS check must not lock out real Windows. Run on Windows, not on Wine.

#include "app/windows_check.hpp"
#include "support/check.hpp"

#include <cstdio>

int main() {
	CHECK(!tegu::running_on_wine_or_reactos());
	std::printf("%s real_windows_is_not_flagged\n", tegu::test::failed ? "FAIL" : "ok  ");
	return tegu::test::failed ? 1 : 0;
}
