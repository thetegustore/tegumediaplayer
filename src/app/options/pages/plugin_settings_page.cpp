// What the user can set for one plugin, made from the settings the plugin declares

#include "app/file_dialog.hpp"
#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "app/window_text.hpp"
#include "plugins/file_handlers.hpp"
#include "util/utf8.hpp"

#include <commctrl.h>

#include <algorithm>
#include <cmath>

namespace tegu {

namespace {

class plugin_settings_page final : public options_page {
public:
	explicit plugin_settings_page(plugin_description plugin)
		: m_plugin(std::move(plugin)), m_plugin_id(plugin_id(m_plugin)), m_id("plugin:" + m_plugin_id), m_title(from_utf8(m_plugin.name)) {}

	std::string_view id() const override { return m_id; }
	std::wstring_view title() const override { return m_title; }
	bool nested() const override { return true; }

	void create(HWND window) override {
		m_window = window;
		m_rows.create(window);
		for (const plugin_setting& setting : m_plugin.settings.settings) {
			std::wstring label = from_utf8(setting.label);
			std::wstring help_text = from_utf8(setting.help);
			const wchar_t* help = help_text.empty() ? nullptr : help_text.c_str();
			control c;
			switch (setting.kind) {
			case msg::toggle:
				c.box = m_rows.add_check(label.c_str(), help);
				break;
			case msg::number:
				c.box = m_rows.add_decimal(label.c_str(), help);
				break;
			case msg::choice: {
				std::vector<std::wstring> names;
				for (const std::string& name : setting.choices)
					names.push_back(from_utf8(name));
				c.box = m_rows.add_choice(label.c_str(), names, help);
				break;
			}
			case msg::text:
				c.box = m_rows.add_text(label.c_str(), help);
				break;
			case msg::file:
			case msg::folder:
				c.box = m_rows.add_path(label.c_str(), c.browse, help);
				break;
			case msg::label:
				m_rows.add_note(label.c_str());
				break;
			case msg::group:
				m_rows.add_heading(label.c_str());
				break;
			case msg::group_end:
				m_rows.end_group();
				break;
			}
			m_controls.push_back(c);
		}
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	void load(const settings& values) override {
		auto stored = values.plugin_settings.find(m_plugin_id);
		const std::vector<plugin_setting>& settings = m_plugin.settings.settings;
		std::vector<std::string> shown = setting_values(settings, stored == values.plugin_settings.end() ? plugin_setting_values() : stored->second);
		for (size_t i = 0; i < settings.size(); i++) {
			HWND box = m_controls[i].box;
			if (!has_value(settings[i]))
				continue;
			switch (settings[i].kind) {
			case msg::toggle:
				set_checked(box, shown[i] == "1");
				break;
			case msg::choice:
				select(box, int(parse_setting_number(shown[i]).value_or(0)));
				break;
			default:
				SetWindowTextW(box, from_utf8(shown[i]).c_str());
				break;
			}
		}
	}

	// Only values other than the defaults are kept, so a plugin's new defaults reach the user
	void store(settings& values) const override {
		plugin_setting_values& stored = values.plugin_settings[m_plugin_id];
		const std::vector<plugin_setting>& settings = m_plugin.settings.settings;
		for (size_t i = 0; i < settings.size(); i++) {
			if (!has_value(settings[i]))
				continue;
			std::string value = valid_setting_value(settings[i], control_value(settings[i], m_controls[i].box));
			if (value == default_setting_value(settings[i]))
				stored.erase(settings[i].id);
			else
				stored[settings[i].id] = std::move(value);
		}
		if (stored.empty())
			values.plugin_settings.erase(m_plugin_id);
	}

	// A Browse button puts the chosen path in its box, which changes the setting
	bool command(HWND control, UINT code) override {
		if (code != BN_CLICKED)
			return false;
		const std::vector<plugin_setting>& settings = m_plugin.settings.settings;
		for (size_t i = 0; i < settings.size(); i++) {
			if (m_controls[i].browse != control)
				continue;
			std::optional<std::wstring> path;
			if (settings[i].kind == msg::folder)
				path = pick_folder(m_window);
			else
				path = pick_file(m_window, from_utf8(settings[i].filter_name), from_utf8(settings[i].filter_patterns));
			if (path)
				SetWindowTextW(m_controls[i].box, path->c_str());
			return true;
		}
		return false;
	}

	// The arrows beside a number step it through the setting's range
	bool notify(const NMHDR& header, LRESULT& result, bool& changed) override {
		if (header.code != UDN_DELTAPOS)
			return false;
		auto box = reinterpret_cast<HWND>(SendMessageW(header.hwndFrom, UDM_GETBUDDY, 0, 0));
		const std::vector<plugin_setting>& settings = m_plugin.settings.settings;
		for (size_t i = 0; i < settings.size(); i++) {
			if (m_controls[i].box != box || settings[i].kind != msg::number)
				continue;
			const plugin_setting& s = settings[i];
			const auto& change = reinterpret_cast<const NMUPDOWN&>(header);
			float now = parse_setting_number(to_utf8(window_text(box))).value_or(parse_setting_number(s.default_value).value_or(s.minimum));

			// Counting steps from the minimum keeps the number on the setting's steps
			double steps = std::round((double(now) - s.minimum) / s.step) + change.iDelta;
			float next = std::clamp(float(s.minimum + steps * s.step), s.minimum, s.maximum);
			SetWindowTextW(box, from_utf8(format_setting_number(next)).c_str());
			result = 1; // the arrows keep their own position
			changed = false; // the box's text change counts as the change
			return true;
		}
		return false;
	}

private:
	struct control {
		HWND box = nullptr; // none for a label or a group
		HWND browse = nullptr;
	};

	// The text a control shows for its setting, as the setting's value
	static std::string control_value(const plugin_setting& setting, HWND box) {
		switch (setting.kind) {
		case msg::toggle:
			return checked(box) ? "1" : "0";
		case msg::choice:
			return std::to_string(selected(box));
		default:
			return to_utf8(window_text(box));
		}
	}

	plugin_description m_plugin;
	std::string m_plugin_id;
	std::string m_id;
	std::wstring m_title;
	HWND m_window = nullptr;
	option_rows m_rows;
	std::vector<control> m_controls; // in the order of the plugin's settings
};

}

std::unique_ptr<options_page> make_plugin_settings_page(plugin_description plugin) {
	return std::make_unique<plugin_settings_page>(std::move(plugin));
}

}
