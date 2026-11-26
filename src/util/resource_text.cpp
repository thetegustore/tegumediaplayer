#include "util/resource_text.hpp"

#include "util/utf8.hpp"

#include <string_view>

namespace tegu {

std::wstring resource_text(HMODULE module, int id) {
	HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
	if (!found)
		return {};
	HGLOBAL loaded = LoadResource(module, found);
	const void* data = loaded ? LockResource(loaded) : nullptr;
	if (!data)
		return {};
	return from_utf8(std::string_view(static_cast<const char*>(data), SizeofResource(module, found)));
}

}
