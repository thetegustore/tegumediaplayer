// Reading the settings a plugin declares, the text of their values, and the settings message that
// fills the plugin's struct

#include "plugins/plugin_settings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <tegu/plugin.h>

#include <cstring>
#include <vector>

using namespace tegu;

namespace {

// Settings declared as a plugin declares them, with the macros of the plugin interface
struct sample_settings {
	bool loud;
	float gain;
	int filter;
	const char* label;
	const char* bank;
	const char* folder;
};
using tegu_settings_type = sample_settings;
constexpr auto sample_list = tegudetail::setting_list(
	TEGU_HELP(TEGU_TOGGLE(loud, "Loud", true), "Plays louder."),
	TEGU_NUMBER(gain, "Gain", -12.0f, 12.0f, 0.5f, 3.0f),
	TEGU_CHOICE(filter, "Filter", "None|Linear|Cubic", 2),
	TEGU_TEXT(label, "Label", "plain"),
	TEGU_FILE(bank, "Bank", "Banks|*.wdb"),
	TEGU_FOLDER(folder, "Folder"));
struct sample_encoder {
	static constexpr std::vector<uint8_t> encode() { return tegudetail::encode_settings_info(sample_list); }
};
constexpr auto sample_info = tegudetail::to_array<sample_encoder>();

std::vector<plugin_setting> sample() {
	std::string error;
	std::optional<plugin_settings_layout> layout = parse_plugin_settings(sample_info, error);
	CHECK(layout.has_value());
	return layout ? layout->settings : std::vector<plugin_setting>();
}

void reads_what_the_macros_declare() {
	std::vector<plugin_setting> s = sample();
	CHECK(s.size() == 6);
	if (s.size() != 6)
		return;
	CHECK(s[0].id == "loud" && s[0].kind == msg::toggle && s[0].type == value_type::boolean && s[0].default_value == "1");
	CHECK(s[0].help == "Plays louder." && s[1].help.empty());
	CHECK(s[1].id == "gain" && s[1].label == "Gain" && s[1].kind == msg::number && s[1].type == value_type::number);
	CHECK(s[1].minimum == -12 && s[1].maximum == 12 && s[1].step == 0.5f && s[1].default_value == "3");
	CHECK(s[2].type == value_type::integer && (s[2].choices == std::vector<std::string>{"None", "Linear", "Cubic"}) && s[2].default_value == "2");
	CHECK(s[3].default_value == "plain");
	CHECK(s[4].kind == msg::file && s[4].filter_name == "Banks" && s[4].filter_patterns == "*.wdb");
	CHECK(s[5].id == "folder" && s[5].kind == msg::folder && s[5].default_value.empty());
}

void rejects_damaged_info() {
	std::string error;
	std::vector<uint8_t> bytes(sample_info.begin(), sample_info.end());
	bytes[4] = 0xFF; // a size past the end
	CHECK(!parse_plugin_settings(bytes, error) && error == to_utf8(ui_string(str::plugin_settings::damaged_info)));
	CHECK(!parse_plugin_settings(std::span<const uint8_t>(sample_info).first(6), error));
}

// A setting the player can't show is left out, and the others stay
void leaves_out_settings_it_cant_show() {
	message_writer m(msg::settings_info);
	m.begin_record(msg::settings_info_field::setting);
	m.add_text(msg::setting_field::id, "gain");
	m.add_int(msg::setting_field::kind, msg::number);
	m.add_int(msg::setting_field::value_type, int64_t(value_type::number));
	m.add_number(msg::setting_field::step, 0); // a number needs a step
	m.end_record();
	m.begin_record(msg::settings_info_field::setting);
	m.add_text(msg::setting_field::id, "loud");
	m.add_int(msg::setting_field::kind, msg::toggle);
	m.add_int(msg::setting_field::value_type, int64_t(value_type::text)); // not a toggle's type
	m.end_record();
	m.begin_record(msg::settings_info_field::setting);
	m.add_text(msg::setting_field::id, "quiet");
	m.add_int(msg::setting_field::kind, msg::toggle);
	m.end_record();
	std::string error;
	std::optional<plugin_settings_layout> layout = parse_plugin_settings(m.bytes(), error);
	CHECK(layout && layout->settings.size() == 1 && layout->settings[0].id == "quiet");
}

// A kind of a later version shows as an editor of its value's type
void a_later_kind_shows_as_its_value_type() {
	message_writer m(msg::settings_info);
	m.begin_record(msg::settings_info_field::setting);
	m.add_text(msg::setting_field::id, "color");
	m.add_text(msg::setting_field::label, "Color");
	m.add_int(msg::setting_field::kind, 99);
	m.add_int(msg::setting_field::value_type, int64_t(value_type::text));
	m.add_text(msg::setting_field::default_value, "#ff0000");
	m.end_record();
	m.begin_record(msg::settings_info_field::setting);
	m.add_text(msg::setting_field::label, "A newer note");
	m.add_int(msg::setting_field::kind, 100);
	m.end_record();
	std::string error;
	std::optional<plugin_settings_layout> layout = parse_plugin_settings(m.bytes(), error);
	CHECK(layout && layout->settings.size() == 2);
	if (!layout || layout->settings.size() != 2)
		return;
	CHECK(layout->settings[0].kind == msg::text && layout->settings[0].default_value == "#ff0000");
	CHECK(layout->settings[1].kind == msg::label && !has_value(layout->settings[1]));
}

void values_come_into_the_settings_range() {
	std::vector<plugin_setting> settings = sample();
	if (settings.size() != 6)
		return;
	CHECK(valid_setting_value(settings[0], "0") == "0");
	CHECK(valid_setting_value(settings[0], "yes") == "1");
	CHECK(valid_setting_value(settings[1], "-2.5") == "-2.5");
	CHECK(valid_setting_value(settings[1], "40") == "12");
	CHECK(valid_setting_value(settings[1], "loud") == "3");
	CHECK(valid_setting_value(settings[2], "0") == "0");
	CHECK(valid_setting_value(settings[2], "3") == "2");
	CHECK(valid_setting_value(settings[2], "1.5") == "2");
	CHECK(valid_setting_value(settings[3], "anything") == "anything");
	CHECK(valid_setting_value(settings[4], "C:\\bank.wdb") == "C:\\bank.wdb");
}

void values_by_id_fill_their_settings() {
	std::vector<plugin_setting> settings = sample();
	plugin_setting_values values = {{"gain", "-1"}, {"label", "mine"}, {"gone", "x"}};
	CHECK((setting_values(settings, values) == std::vector<std::string>{"1", "-1", "2", "mine", "", ""}));
}

void numbers_read_back_as_written() {
	for (float value : {0.0f, -2.5f, 0.1f, 123456.78f, 1e-7f}) {
		std::optional<float> read = parse_setting_number(format_setting_number(value));
		CHECK(read && *read == value);
	}
	CHECK(!parse_setting_number("") && !parse_setting_number("1x") && !parse_setting_number("inf"));
}

// The plugin's struct starts with the defaults, and the settings message fills it with the values in
// their own types
void the_settings_message_fills_the_plugins_struct() {
	sample_settings values = {};
	tegudetail::settings_binding binding;
	binding.values = &values;
	binding.settings = sample_list;
	binding.apply_defaults();
	CHECK(values.loud && values.gain == 3 && values.filter == 2 && std::strcmp(values.label, "plain") == 0 && values.bank[0] == 0);

	std::vector<plugin_setting> settings = sample();
	std::vector<uint8_t> message = settings_message(settings, setting_values(settings, {{"loud", "0"}, {"gain", "-2.5"}, {"filter", "1"}, {"bank", "C:\\a.wdb"}}));
	std::optional<message_reader> m = message_reader::parse(message);
	CHECK(m && m->type == msg::settings);
	if (!m)
		return;
	binding.apply(m->fields);
	CHECK(!values.loud && values.gain == -2.5f && values.filter == 1 && std::strcmp(values.label, "plain") == 0 && std::strcmp(values.bank, "C:\\a.wdb") == 0);
}

// A value of another type than the plugin's setting leaves the setting as it was
void a_value_of_another_type_is_ignored() {
	sample_settings values = {};
	tegudetail::settings_binding binding;
	binding.values = &values;
	binding.settings = sample_list;
	binding.apply_defaults();
	message_writer m(msg::settings);
	m.begin_record(msg::settings_field::value);
	m.add_text(msg::setting_value_field::id, "gain");
	m.add_text(msg::setting_value_field::value, "7");
	m.end_record();
	std::optional<message_reader> reader = message_reader::parse(m.bytes());
	CHECK(reader.has_value());
	if (reader)
		binding.apply(reader->fields);
	CHECK(values.gain == 3);
}

// Labels and groups hold no value, yet keep their place in the lists of values
namespace grouped {
struct grouped_settings {
	bool loud;
	bool quiet;
};
using tegu_settings_type = grouped_settings;
constexpr auto grouped_list = tegudetail::setting_list(
	TEGU_LABEL("A note"),
	TEGU_GROUP("Volume"),
	TEGU_TOGGLE(loud, "Loud", true),
	TEGU_END_GROUP(),
	TEGU_TOGGLE(quiet, "Quiet", false));
struct encoder {
	static constexpr std::vector<uint8_t> encode() { return tegudetail::encode_settings_info(grouped_list); }
};
}

void labels_and_groups_hold_no_value() {
	std::string error;
	std::optional<plugin_settings_layout> layout = parse_plugin_settings(tegudetail::to_array<grouped::encoder>(), error);
	CHECK(layout && layout->settings.size() == 5);
	if (!layout || layout->settings.size() != 5)
		return;
	const std::vector<plugin_setting>& s = layout->settings;
	CHECK(s[0].kind == msg::label && s[0].label == "A note" && !has_value(s[0]));
	CHECK(s[1].kind == msg::group && s[1].label == "Volume" && !has_value(s[1]));
	CHECK(s[3].kind == msg::group_end && !has_value(s[3]));
	CHECK(has_value(s[2]) && has_value(s[4]));
	CHECK(valid_setting_value(s[0], "anything").empty());
	CHECK((setting_values(s, {{"quiet", "1"}}) == std::vector<std::string>{"", "", "1", "", "1"}));
}

}

int main() {
	const test::test_case tests[] = {
		{"reads_what_the_macros_declare", reads_what_the_macros_declare},
		{"rejects_damaged_info", rejects_damaged_info},
		{"leaves_out_settings_it_cant_show", leaves_out_settings_it_cant_show},
		{"a_later_kind_shows_as_its_value_type", a_later_kind_shows_as_its_value_type},
		{"values_come_into_the_settings_range", values_come_into_the_settings_range},
		{"values_by_id_fill_their_settings", values_by_id_fill_their_settings},
		{"numbers_read_back_as_written", numbers_read_back_as_written},
		{"the_settings_message_fills_the_plugins_struct", the_settings_message_fills_the_plugins_struct},
		{"a_value_of_another_type_is_ignored", a_value_of_another_type_is_ignored},
		{"labels_and_groups_hold_no_value", labels_and_groups_hold_no_value},
	};
	return test::run_tests(tests);
}
