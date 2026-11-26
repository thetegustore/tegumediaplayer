#pragma once

namespace tegu {

// Runs a plugin process, for a command line that starts with plugin_host_argument, and returns its
// exit code. The arguments are the ones after plugin_host_argument: the pipe to read, the pipe to
// write and the plugin DLL's path.
int run_plugin_host(int argc, wchar_t** argv);

}
