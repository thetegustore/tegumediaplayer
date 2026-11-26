#pragma once

#include <string>

#include <windows.h>

namespace tegu {

// The text of an RCDATA resource of the module, read as UTF-8. Empty when the module has no such
// resource.
std::wstring resource_text(HMODULE module, int id);

}
