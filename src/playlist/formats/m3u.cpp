// M3U playlists: a location on each line, with #EXTINF lines giving the length and title of the
// location after them. The .m3u8 extension marks UTF-8 text. HLS streams use the same extension,
// and RFC 8216 tags them in ways a playlist of files never is.

#include "playlist/formats/formats.hpp"

#include "ui_strings.hpp"
#include "util/file_uri.hpp"
#include "util/utf8.hpp"

#include <windows.h>

#include <cmath>
#include <cwchar>

namespace tegu {

namespace {

constexpr std::string_view utf8_bom = "\xEF\xBB\xBF";

// Tags every HLS media playlist and every HLS master playlist has, RFC 8216 sections 4.3.3.1 and
// 4.3.4.2
constexpr std::wstring_view hls_tags[] = {L"#EXT-X-TARGETDURATION", L"#EXT-X-STREAM-INF"};

constexpr std::wstring_view extinf = L"#EXTINF:";

std::wstring_view trim(std::wstring_view text) {
	size_t start = text.find_first_not_of(L" \t\r");
	if (start == std::wstring_view::npos)
		return {};
	size_t end = text.find_last_not_of(L" \t\r");
	return text.substr(start, end - start + 1);
}

// "#EXTINF:<seconds> <attributes>,<title>", where the attributes, such as tvg-name="a,b", may hold
// commas in quotes. A length of 0 or less is unknown.
void read_extinf(std::wstring_view info, playlist_item& item) {
	std::wstring text(info);
	double seconds = std::wcstod(text.c_str(), nullptr);
	if (std::isfinite(seconds) && seconds > 0)
		item.duration = seconds;
	bool quoted = false;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == L'"')
			quoted = !quoted;
		else if (text[i] == L',' && !quoted) {
			item.title = std::wstring(trim(std::wstring_view(text).substr(i + 1)));
			return;
		}
	}
}

std::optional<std::vector<playlist_item>> read_text(std::wstring_view text, const std::filesystem::path& folder) {
	std::vector<playlist_item> items;
	playlist_item next;
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find(L'\n', start);
		if (end == std::wstring_view::npos)
			end = text.size();
		std::wstring_view line = trim(text.substr(start, end - start));
		start = end + 1;

		if (line.starts_with(L"#")) {
			for (std::wstring_view tag : hls_tags) {
				if (line.starts_with(tag))
					return std::nullopt;
			}
			if (line.starts_with(extinf))
				read_extinf(line.substr(extinf.size()), next);
			continue;
		}
		if (line.empty())
			continue;

		// A URL other than a file URI stays as it is
		if (has_uri_scheme(line)) {
			std::optional<std::filesystem::path> path = path_from_uri(line, folder);
			next.location = path ? path->wstring() : std::wstring(line);
		} else {
			std::filesystem::path path(line);
			next.location = (folder / path.make_preferred()).lexically_normal().wstring();
		}
		items.push_back(std::move(next));
		next = {};
	}
	return items;
}

std::string_view without_bom(std::span<const uint8_t> bytes) {
	std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
	if (text.starts_with(utf8_bom))
		text.remove_prefix(utf8_bom.size());
	return text;
}

std::optional<std::vector<playlist_item>> read_m3u8(std::span<const uint8_t> bytes, const std::filesystem::path& folder) {
	return read_text(from_utf8(without_bom(bytes)), folder);
}

// Without a byte order mark, text that is valid UTF-8 is taken as UTF-8, since text in a code page
// seldom is
std::optional<std::vector<playlist_item>> read_m3u(std::span<const uint8_t> bytes, const std::filesystem::path& folder) {
	std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
	if (text.starts_with(utf8_bom) || is_utf8(text))
		return read_m3u8(bytes, folder);
	return read_text(from_code_page(text, CP_ACP), folder);
}

// Both extensions are written in UTF-8, which holds every file name
std::string write(std::span<const playlist_item> items, const std::filesystem::path& folder) {
	std::wstring text = L"#EXTM3U\n";
	for (const playlist_item& item : items) {
		if (!item.title.empty() || item.duration) {
			std::wstring title = item.title;
			for (wchar_t& c : title) {
				if (c == L'\r' || c == L'\n')
					c = L' ';
			}
			long seconds = item.duration ? std::lround(*item.duration) : -1;
			text += std::wstring(extinf) + std::to_wstring(seconds) + L"," + title + L"\n";
		}
		std::optional<std::filesystem::path> inside = location_in_folder(item.location, folder);
		text += (inside ? inside->wstring() : item.location) + L"\n";
	}
	return to_utf8(text);
}

}

const playlist_format m3u8_format = {str::playlist_formats::m3u8, "m3u8", read_m3u8, write};
const playlist_format m3u_format = {str::playlist_formats::m3u, "m3u", read_m3u, write};

}
