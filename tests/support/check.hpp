#pragma once

#include <cstdio>

namespace tegu::test {

// Set by a failed CHECK. The test runner reports it in its exit code.
inline bool failed = false;

}

// Reports a failed condition and keeps the test running
#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			std::fprintf(stderr, "%s(%d): CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
			::tegu::test::failed = true; \
		} \
	} while (false)
