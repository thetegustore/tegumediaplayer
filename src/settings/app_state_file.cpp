#include "settings/app_state_file.hpp"

#include "settings/app_data.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

using json = nlohmann::json;

namespace {

constexpr enum_name<repeat_mode> repeat_names[] = {
	{repeat_mode::off, "off"},
	{repeat_mode::playlist, "playlist"},
	{repeat_mode::file, "file"},
};

}

app_state_file::app_state_file(std::filesystem::path path) : m_file(std::move(path)) {
}

std::filesystem::path app_state_file::default_path() {
	return app_data_file(L"state.json");
}

app_state app_state_file::load() {
	const json& document = m_file.load();
	app_state values;
	int volume_percent = 100;
	read_integer(&document, "volume", volume_percent);
	values.volume = float(volume_percent) / 100;
	read_bool(&document, "muted", values.muted);

	if (const json* window = find_object(document, "window")) {
		window_place place;
		read_integer(window, "left", place.left);
		read_integer(window, "top", place.top);
		read_integer(window, "right", place.right);
		read_integer(window, "bottom", place.bottom);
		read_bool(window, "maximized", place.maximized);
		if (place.right > place.left && place.bottom > place.top)
			values.window = place;
	}

	auto positions = document.find("positions");
	if (positions != document.end() && positions->is_array()) {
		for (const json& entry : *positions) {
			std::string path;
			file_position p;
			read_string(&entry, "path", path);
			read_integer(&entry, "seconds", p.seconds);
			p.path = from_utf8(path);
			if (!p.path.empty() && p.seconds > 0 && values.positions.size() < max_positions)
				values.positions.push_back(std::move(p));
		}
	}

	read_enum(&document, "repeat", repeat_names, values.repeat);
	read_string(&document, "visualizer", values.visualizer);

	if (const json* playlist = find_object(document, "playlist")) {
		read_bool(playlist, "shuffle", values.shuffle);
		read_bool(playlist, "shown", values.playlist_shown);
		read_integer(playlist, "width", values.playlist_width);
		values.playlist_width = std::max(values.playlist_width, 0);

		// Columns without an ID are left out, and widths that aren't above 0 are the column's own
		auto columns = playlist->find("columns");
		if (columns != playlist->end() && columns->is_array()) {
			values.playlist_columns.emplace();
			for (const json& entry : *columns) {
				playlist_column column;
				read_string(&entry, "id", column.id);
				read_integer(&entry, "width", column.width);
				column.width = std::max(column.width, 0);
				if (!column.id.empty())
					values.playlist_columns->push_back(std::move(column));
			}
		}
	}

	if (const json* exported = find_object(document, "export")) {
		export_choices& choices = values.last_export;
		read_string(exported, "format", choices.format);
		read_integer(exported, "sample_rate", choices.sample_rate);
		read_string(exported, "layout", choices.layout);

		// State files from before layouts give a count of 1 or 2 for a mix down
		if (!exported->contains("layout")) {
			int channels = 0;
			read_integer(exported, "channels", channels);
			choices.layout = channels == 1 ? "mono" : channels == 2 ? "stereo" : "";
		}
		std::string folder;
		read_string(exported, "folder", folder);
		choices.folder = from_utf8(folder);
		if (const json* qualities = find_object(*exported, "qualities")) {
			for (const auto& [format, index] : qualities->items()) {
				if (index.is_number_integer() && index.get<int>() >= 0)
					choices.qualities[format] = index.get<int>();
			}
		}
	}
	return values;
}

bool app_state_file::save(const app_state& values) {
	json document = m_file.document();
	document["volume"] = std::lround(values.volume * 100);
	document["muted"] = values.muted;

	if (values.window) {
		const window_place& place = *values.window;
		document["window"] = {{"left", place.left}, {"top", place.top}, {"right", place.right}, {"bottom", place.bottom}, {"maximized", place.maximized}};
	} else {
		document.erase("window");
	}

	json positions = json::array();
	for (const file_position& p : values.positions)
		positions.push_back({{"path", to_utf8(p.path)}, {"seconds", p.seconds}});
	document["positions"] = std::move(positions);
	if (values.repeat)
		document["repeat"] = name_of(repeat_names, *values.repeat);
	else
		document.erase("repeat");
	document["visualizer"] = values.visualizer;

	json& playlist = object_at(document, "playlist");
	for (const char* retired : {"items", "current"})
		playlist.erase(retired);
	playlist["shuffle"] = values.shuffle;
	playlist["shown"] = values.playlist_shown;
	playlist["width"] = values.playlist_width;
	if (values.playlist_columns) {
		json columns = json::array();
		for (const playlist_column& column : *values.playlist_columns)
			columns.push_back({{"id", column.id}, {"width", column.width}});
		playlist["columns"] = std::move(columns);
	} else {
		playlist.erase("columns");
	}

	const export_choices& choices = values.last_export;
	json& exported = object_at(document, "export");
	exported["format"] = choices.format;
	exported["sample_rate"] = choices.sample_rate;
	exported["layout"] = choices.layout;
	exported.erase("channels");
	exported["folder"] = to_utf8(choices.folder);
	exported["qualities"] = json(choices.qualities);
	return m_file.save(std::move(document));
}

}
