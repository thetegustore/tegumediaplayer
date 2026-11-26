#include "plugins/plugin_settings.hpp"

#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace tegu {

namespace {

// The type of the values of a kind this player knows
std::optional<value_type> value_type_of(msg::setting_kind kind) {
	switch (kind) {
	case msg::toggle:
		return value_type::boolean;
	case msg::number:
		return value_type::number;
	case msg::choice:
		return value_type::integer;
	case msg::text:
	case msg::file:
	case msg::folder:
		return value_type::text;
	default:
		return std::nullopt;
	}
}

// What the options window shows for a kind this player doesn't know: an editor for its value's type,
// or its label when it has no value
msg::setting_kind kind_for(std::optional<value_type> type) {
	if (!type)
		return msg::label;
	switch (*type) {
	case value_type::boolean:
		return msg::toggle;
	case value_type::number:
	case value_type::integer:
		return msg::number;
	case value_type::text:
		return msg::text;
	default:
		return msg::label;
	}
}

// The default value of the record as text, from the field of the setting's type
std::string default_text(const record_reader& record, value_type type) {
	uint16_t f = msg::setting_field::default_value;
	switch (type) {
	case value_type::boolean:
		return record.get_bool(f).value_or(false) ? "1" : "0";
	case value_type::number:
		return format_setting_number(float(record.get_number(f).value_or(0)));
	case value_type::integer:
		return std::to_string(record.get_int(f).value_or(0));
	default:
		return std::string(record.get_text(f).value_or(""));
	}
}

// A setting from its record, or nothing for one that can't be shown
std::optional<plugin_setting> read_setting(const record_reader& record) {
	namespace f = msg::setting_field;
	std::optional<int64_t> kind = record.get_int(f::kind);
	if (!kind)
		return std::nullopt;
	plugin_setting setting;
	setting.label = record.get_text(f::label).value_or("");
	setting.kind = msg::setting_kind(*kind);
	if (*kind >= msg::label && *kind <= msg::group_end)
		return setting;

	// A kind of a later version shows as its value's type, which a known kind must keep
	std::optional<int64_t> declared = record.get_int(f::value_type);
	std::optional<value_type> type = declared ? std::optional<value_type>(value_type(*declared)) : std::nullopt;
	std::optional<value_type> known = value_type_of(setting.kind);
	if (known && type && *known != *type)
		return std::nullopt;
	if (!known) {
		setting.kind = kind_for(type);
		if (setting.kind == msg::label)
			return setting;
	}
	setting.type = known ? *known : *type;
	setting.id = record.get_text(f::id).value_or("");
	if (setting.id.empty())
		return std::nullopt;

	if (setting.kind == msg::number) {
		bool integer = setting.type == value_type::integer;
		setting.minimum = float(record.get_number(f::minimum).value_or(integer ? -1e9 : 0));
		setting.maximum = float(record.get_number(f::maximum).value_or(integer ? 1e9 : 0));
		setting.step = float(record.get_number(f::step).value_or(1));
		if (!std::isfinite(setting.minimum) || !std::isfinite(setting.maximum) || setting.minimum > setting.maximum || !std::isfinite(setting.step) || setting.step <= 0)
			return std::nullopt;
	}
	record.each(f::choice, value_type::text, [&](const field_view& name) { setting.choices.emplace_back(record_reader::text_of(name)); });
	if (setting.kind == msg::choice && setting.choices.empty())
		return std::nullopt;
	setting.filter_name = record.get_text(f::filter_name).value_or("");
	setting.filter_patterns = record.get_text(f::filter_patterns).value_or("");
	setting.help = record.get_text(f::help).value_or("");
	setting.default_value = default_text(record, setting.type);
	if (setting.kind == msg::choice)
		setting.default_value = std::to_string(std::clamp<int64_t>(record.get_int(f::default_value).value_or(0), 0, int64_t(setting.choices.size()) - 1));
	else
		setting.default_value = valid_setting_value(setting, setting.default_value);
	return setting;
}

}

std::optional<plugin_settings_layout> parse_plugin_settings(std::span<const uint8_t> bytes, std::string& error) {
	std::optional<message_reader> m = message_reader::parse(bytes);
	if (!m || m->type != msg::settings_info) {
		error = to_utf8(ui_string(str::plugin_settings::damaged_info));
		return std::nullopt;
	}
	plugin_settings_layout layout;
	m->fields.each(msg::settings_info_field::setting, value_type::record, [&](const field_view& field) {
		std::optional<record_reader> record = record_reader::parse(field.value);
		if (std::optional<plugin_setting> setting = record ? read_setting(*record) : std::nullopt)
			layout.settings.push_back(std::move(*setting));
	});
	return layout;
}

std::string format_setting_number(float value) {
	char text[32];
	auto [end, ec] = std::to_chars(text, text + sizeof(text), value);
	return std::string(text, end);
}

std::optional<float> parse_setting_number(std::string_view text) {
	float value = 0;
	auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (ec != std::errc() || end != text.data() + text.size() || !std::isfinite(value))
		return std::nullopt;
	return value;
}

bool has_value(const plugin_setting& setting) {
	return !setting.id.empty();
}

std::string default_setting_value(const plugin_setting& setting) {
	return setting.default_value;
}

std::string valid_setting_value(const plugin_setting& setting, std::string_view text) {
	if (!has_value(setting))
		return "";
	std::optional<float> number = parse_setting_number(text);
	switch (setting.kind) {
	case msg::toggle:
		if (text == "0" || text == "1")
			return std::string(text);
		break;
	case msg::number:
		if (number) {
			float value = std::clamp(*number, setting.minimum, setting.maximum);
			return setting.type == value_type::integer ? std::to_string(int64_t(std::round(value))) : format_setting_number(value);
		}
		break;
	case msg::choice:
		if (number && *number >= 0 && *number < float(setting.choices.size()) && *number == std::floor(*number))
			return std::to_string(int(*number));
		break;
	default:
		return std::string(text);
	}
	return setting.default_value;
}

std::vector<std::string> setting_values(const std::vector<plugin_setting>& settings, const plugin_setting_values& values) {
	std::vector<std::string> result;
	for (const plugin_setting& setting : settings) {
		auto it = values.find(setting.id);
		result.push_back(it == values.end() ? default_setting_value(setting) : valid_setting_value(setting, it->second));
	}
	return result;
}

std::vector<uint8_t> settings_message(const std::vector<plugin_setting>& settings, const std::vector<std::string>& values) {
	namespace f = msg::setting_value_field;
	message_writer m(msg::settings);
	for (size_t i = 0; i < settings.size() && i < values.size(); i++) {
		const plugin_setting& s = settings[i];
		if (!has_value(s))
			continue;
		std::string text = valid_setting_value(s, values[i]);
		m.begin_record(msg::settings_field::value);
		m.add_text(f::id, s.id);
		switch (s.type) {
		case value_type::boolean:
			m.add_bool(f::value, text == "1");
			break;
		case value_type::number:
			m.add_number(f::value, parse_setting_number(text).value_or(0));
			break;
		case value_type::integer:
			m.add_int(f::value, int64_t(parse_setting_number(text).value_or(0)));
			break;
		default:
			m.add_text(f::value, text);
			break;
		}
		m.end_record();
	}
	return m.bytes();
}

}
