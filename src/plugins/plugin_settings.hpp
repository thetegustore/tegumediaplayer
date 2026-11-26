#pragma once

#include <tegu/message.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tegu {

// A setting a plugin declares in its settings_info message. The player handles each setting's value
// as text, the form its settings file, the options window and the pipe to the plugin process all
// use, and turns it into a value of the setting's type only for the plugin.
struct plugin_setting {
	std::string id;
	std::string label;

	// What the options window shows. A kind of a later version of the interface shows as the kind of
	// its value's type.
	msg::setting_kind kind = msg::toggle;
	value_type type = value_type::boolean; // of its value

	// For a number
	float minimum = 0;
	float maximum = 0;
	float step = 1;

	std::string default_value;
	std::vector<std::string> choices; // the names of a choice
	std::string filter_name;          // the files a file setting picks, such as "Samples"
	std::string filter_patterns;      // such as "*.smp"
	std::string help;                 // empty for none

	bool operator==(const plugin_setting&) const = default;
};

// The values the user set for a plugin, by setting ID. A setting without one has its default.
using plugin_setting_values = std::map<std::string, std::string>;

// What a plugin's settings section declares
struct plugin_settings_layout {
	std::vector<plugin_setting> settings;
};

// Reads the settings_info message at the start of the bytes, which come from a file nothing has
// checked. Returns nothing and sets the reason when the bytes don't hold one.
std::optional<plugin_settings_layout> parse_plugin_settings(std::span<const uint8_t> bytes, std::string& error);

// The text of a number setting's value
std::string format_setting_number(float value);

// A number written as format_setting_number() writes it, or nothing for text that isn't one
std::optional<float> parse_setting_number(std::string_view text);

// Whether the setting holds a value, which labels and groups don't. Those have an empty value in
// the lists of values, so each list keeps one entry for each setting.
bool has_value(const plugin_setting& setting);

std::string default_setting_value(const plugin_setting& setting);

// The text as the setting's value, brought into its range, or the default for text that isn't a value
// of the setting's type
std::string valid_setting_value(const plugin_setting& setting, std::string_view text);

// The value of each setting in order, from the values the user set
std::vector<std::string> setting_values(const std::vector<plugin_setting>& settings, const plugin_setting_values& values);

// The settings message that gives the plugin the values, one for each setting in order, as
// setting_values() makes them
std::vector<uint8_t> settings_message(const std::vector<plugin_setting>& settings, const std::vector<std::string>& values);

}
