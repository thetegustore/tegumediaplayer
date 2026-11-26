#pragma once

#include "support/check.hpp"

#include <cstddef>
#include <cstdio>

namespace tegu::test {

struct test_case {
	const char* name;
	void (*run)();
};

// Runs each test and prints whether it passed. Returns the process exit code.
template <size_t N>
int run_tests(const test_case (&tests)[N]) {
	bool any_failed = false;
	for (const test_case& t : tests) {
		failed = false;
		t.run();
		std::printf("%s %s\n", failed ? "FAIL" : "ok  ", t.name);
		any_failed = any_failed || failed;
	}
	return any_failed ? 1 : 0;
}

}
