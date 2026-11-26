#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace tegu {

// File paths written as URIs, as RFC 3986 and the file scheme of RFC 8089 describe them. Characters
// a URI can't hold are percent-encoded as UTF-8.

// Whether the text starts with a URI scheme, such as "http:" or "file:". A drive letter, as in
// "C:\", is not one.
bool has_uri_scheme(std::wstring_view text);

// The file URI of an absolute path, such as file:///C:/My%20Music/a.mp3 for C:\My Music\a.mp3, or
// file://server/share/a.mp3 for \\server\share\a.mp3. A relative path gives a relative reference,
// such as My%20Music/a.mp3.
std::wstring file_uri(const std::filesystem::path& path);

// The file a URI reference names: a file URI, or a reference without a scheme, which resolves against
// the folder. Nothing for a URI of another scheme, such as http.
std::optional<std::filesystem::path> path_from_uri(std::wstring_view uri, const std::filesystem::path& folder);

}
