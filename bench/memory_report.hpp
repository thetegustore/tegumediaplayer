#pragma once

namespace tegu {

// Prints this process's memory use, labeled. GPU memory is what the process holds on the first
// adapter, in its own memory and in system memory the adapter uses.
void print_memory(const char* label);

}
