#pragma once

#include "plugins/plugin_host.hpp"
#include "support/test_delays.hpp"

namespace tegu::test {

// Serves as a plugin process, as tegu::run_plugin_host does, after the start delay of
// support/test_delays.hpp
inline int run_plugin_host(int argc, wchar_t** argv) {
	if (DWORD ms = start_delay_ms())
		Sleep(ms);
	return tegu::run_plugin_host(argc, argv);
}

}
