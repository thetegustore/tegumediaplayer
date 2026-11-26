#include "util/file_uri.hpp"

#include "util/text_compare.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <vector>

namespace tegu {

namespace {

bool is_ascii_letter(wchar_t c) {
	return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
}

// A segment of a path, with every character that a segment can't hold percent-encoded, '/' too
std::wstring escape_segment(std::wstring_view segment) {
	std::wstring text(segment);
	// Up to three bytes of UTF-8 for each UTF-16 unit, each as %XX
	std::vector<wchar_t> out(text.size() * 9 + 1);
	auto size = DWORD(out.size());
	if (FAILED(UrlEscapeW(text.c_str(), out.data(), &size, URL_ESCAPE_SEGMENT_ONLY | URL_ESCAPE_AS_UTF8 | URL_ESCAPE_PERCENT)))
		return text;
	return std::wstring(out.data(), size);
}

// Decodes percent-encoded UTF-8
std::wstring unescape(std::wstring_view text) {
	std::wstring in(text);
	std::vector<wchar_t> out(in.size() + 1);
	auto size = DWORD(out.size());
	if (FAILED(UrlUnescapeW(in.data(), out.data(), &size, URL_UNESCAPE_AS_UTF8)))
		return in;
	return std::wstring(out.data(), size);
}

// The segments of a path between its separators, both kinds of slash, joined with '/' and escaped
std::wstring escaped_segments(std::wstring_view path) {
	std::wstring out;
	size_t start = 0;
	while (start <= path.size()) {
		size_t end = path.find_first_of(L"\\/", start);
		if (end == std::wstring_view::npos)
			end = path.size();
		if (!out.empty() || start > 0)
			out += L'/';
		out += escape_segment(path.substr(start, end - start));
		start = end + 1;
	}
	return out;
}

}

bool has_uri_scheme(std::wstring_view text) {
	// RFC 3986 section 3.1: a letter, then letters, digits, "+", "-" and ".", then ":"
	size_t colon = text.find(L':');
	if (colon == std::wstring_view::npos || colon < 2 || !is_ascii_letter(text[0]))
		return false;
	for (size_t i = 1; i < colon; i++) {
		wchar_t c = text[i];
		if (!is_ascii_letter(c) && !(c >= L'0' && c <= L'9') && c != L'+' && c != L'-' && c != L'.')
			return false;
	}
	return true;
}

std::wstring file_uri(const std::filesystem::path& path) {
	std::wstring text = path.wstring();
	// A UNC path's server is the URI's authority
	if (text.size() > 2 && (text[0] == L'\\' || text[0] == L'/') && (text[1] == L'\\' || text[1] == L'/')) {
		size_t server_end = text.find_first_of(L"\\/", 2);
		if (server_end == std::wstring::npos)
			return L"file://" + escape_segment(text.substr(2));
		return L"file://" + escape_segment(text.substr(2, server_end - 2)) + L"/" + escaped_segments(std::wstring_view(text).substr(server_end + 1));
	}
	// A drive letter stays as it is, colon and all
	if (text.size() > 2 && is_ascii_letter(text[0]) && text[1] == L':' && (text[2] == L'\\' || text[2] == L'/'))
		return L"file:///" + text.substr(0, 2) + L"/" + escaped_segments(std::wstring_view(text).substr(3));
	return escaped_segments(text);
}

std::optional<std::filesystem::path> path_from_uri(std::wstring_view uri, const std::filesystem::path& folder) {
	if (!has_uri_scheme(uri)) {
		std::filesystem::path relative = unescape(uri);
		return (folder / relative.make_preferred()).lexically_normal();
	}

	size_t colon = uri.find(L':');
	if (!equal_ignoring_case(uri.substr(0, colon), L"file"))
		return std::nullopt;
	std::wstring_view rest = uri.substr(colon + 1);
	std::wstring_view authority;
	if (rest.starts_with(L"//")) {
		size_t slash = rest.find(L'/', 2);
		authority = rest.substr(2, slash == std::wstring_view::npos ? std::wstring_view::npos : slash - 2);
		rest = slash == std::wstring_view::npos ? std::wstring_view() : rest.substr(slash);
	}
	std::wstring path = unescape(rest);
	for (wchar_t& c : path) {
		if (c == L'/')
			c = L'\\';
	}

	if (!authority.empty() && !equal_ignoring_case(authority, L"localhost"))
		return std::filesystem::path(L"\\\\" + unescape(authority) + path).lexically_normal();

	// "/C:/a" names C:\a. Old URIs write the drive's colon as "|".
	if (path.size() >= 3 && path[0] == L'\\' && is_ascii_letter(path[1]) && (path[2] == L':' || path[2] == L'|')) {
		path.erase(0, 1);
		path[1] = L':';
	}
	return std::filesystem::path(path).lexically_normal();
}

}
