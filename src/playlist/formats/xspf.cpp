// XSPF playlists, as https://xspf.org/spec describes version 1: a track list whose tracks give
// their location as a URI, their title and their length in milliseconds

#include "playlist/formats/formats.hpp"

#include "ui_strings.hpp"
#include "util/file_uri.hpp"
#include "util/utf8.hpp"

#include <pugixml.hpp>

#include <cmath>
#include <sstream>
#include <string_view>

namespace tegu {

namespace {

constexpr char xspf_namespace[] = "http://xspf.org/ns/0/";

// An element's name without its namespace prefix
std::string_view local_name(const pugi::xml_node& node) {
	std::string_view name = node.name();
	size_t colon = name.find(':');
	return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

pugi::xml_node child(const pugi::xml_node& parent, std::string_view name) {
	for (pugi::xml_node node : parent.children()) {
		if (node.type() == pugi::node_element && local_name(node) == name)
			return node;
	}
	return {};
}

std::wstring text_of(const pugi::xml_node& node) {
	std::wstring text = from_utf8(node.text().get());
	size_t start = text.find_first_not_of(L" \t\r\n");
	if (start == std::wstring::npos)
		return {};
	size_t end = text.find_last_not_of(L" \t\r\n");
	return text.substr(start, end - start + 1);
}

std::optional<std::vector<playlist_item>> read(std::span<const uint8_t> bytes, const std::filesystem::path& folder) {
	pugi::xml_document document;
	if (!document.load_buffer(bytes.data(), bytes.size()))
		return std::nullopt;
	pugi::xml_node root = document.document_element();
	if (local_name(root) != "playlist")
		return std::nullopt;

	std::vector<playlist_item> items;
	for (pugi::xml_node track : child(root, "trackList").children()) {
		if (track.type() != pugi::node_element || local_name(track) != "track")
			continue;
		// A track without a location can't play
		std::wstring location = text_of(child(track, "location"));
		if (location.empty())
			continue;
		playlist_item item;
		std::optional<std::filesystem::path> path = path_from_uri(location, folder);
		item.location = path ? path->wstring() : location;
		item.title = text_of(child(track, "title"));
		double milliseconds = child(track, "duration").text().as_double(-1);
		if (std::isfinite(milliseconds) && milliseconds > 0)
			item.duration = milliseconds / 1000;
		items.push_back(std::move(item));
	}
	return items;
}

std::string write(std::span<const playlist_item> items, const std::filesystem::path& folder) {
	pugi::xml_document document;
	pugi::xml_node declaration = document.append_child(pugi::node_declaration);
	declaration.append_attribute("version") = "1.0";
	declaration.append_attribute("encoding") = "UTF-8";
	pugi::xml_node root = document.append_child("playlist");
	root.append_attribute("version") = "1";
	root.append_attribute("xmlns") = xspf_namespace;

	pugi::xml_node list = root.append_child("trackList");
	for (const playlist_item& item : items) {
		pugi::xml_node track = list.append_child("track");
		std::optional<std::filesystem::path> inside = location_in_folder(item.location, folder);
		std::wstring location = inside ? file_uri(*inside) : has_uri_scheme(item.location) ? item.location : file_uri(item.location);
		track.append_child("location").text() = to_utf8(location).c_str();
		if (!item.title.empty())
			track.append_child("title").text() = to_utf8(item.title).c_str();
		if (item.duration)
			track.append_child("duration").text() = static_cast<long long>(std::llround(*item.duration * 1000));
	}

	std::ostringstream out;
	document.save(out, "\t", pugi::format_default, pugi::encoding_utf8);
	return out.str();
}

}

const playlist_format xspf_format = {str::playlist_formats::xspf, "xspf", read, write};

}
