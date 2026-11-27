// Options for how audio is played

#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "app/window_text.hpp"
#include "audio/audio_devices.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cwctype>

namespace tegu {

namespace {

class audio_page final : public options_page {
public:
	std::string_view id() const override { return "audio"; }
	std::wstring_view title() const override { return ui_string(str::audio_page::title); }

	void create(HWND window) override {
		namespace s = str::audio_page;

		// The default device comes first, named after the device Windows plays to now, and its ID is
		// empty
		std::optional<audio_device> default_device = default_audio_device();
		std::vector<std::wstring> names = {default_device ? format_ui_string(s::default_device, default_device->name) : std::wstring(ui_string(s::default_device_unknown))};
		m_device_ids = {L""};
		for (audio_device& d : audio_devices()) {
			names.push_back(std::move(d.name));
			m_device_ids.push_back(std::move(d.id));
		}

		m_rows.create(window);
		m_rows.add_heading(ui_string(s::output_heading).data());
		m_device = m_rows.add_choice(ui_string(s::device_label).data(), names);
		m_buffer = m_rows.add_number(ui_string(s::buffer_label).data(), audio_buffer_range, ui_string(s::milliseconds_unit).data());
		m_rows.add_heading(ui_string(s::volume_heading).data());
		m_volume_step = m_rows.add_number(ui_string(s::step_label).data(), volume_step_range, ui_string(s::percent_unit).data());
		m_remember_volume = m_rows.add_check(ui_string(s::remember_volume).data());
		m_limiter = m_rows.add_check(ui_string(s::limiter).data());
		m_rows.add_heading(ui_string(s::languages_heading).data());
		m_languages = m_rows.add_text(ui_string(s::languages_label).data(), ui_string(s::languages_help).data());
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	void load(const settings& values) override {
		// A device that isn't plugged in keeps its place in the list, so OK doesn't lose it
		auto it = std::find(m_device_ids.begin(), m_device_ids.end(), values.audio_device);
		if (it == m_device_ids.end()) {
			SendMessageW(m_device, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ui_string(str::audio_page::device_not_connected).data()));
			it = m_device_ids.insert(m_device_ids.end(), values.audio_device);
		}
		select(m_device, int(it - m_device_ids.begin()));

		set_number(m_buffer, values.audio_buffer);
		set_number(m_volume_step, values.volume_step);
		set_checked(m_remember_volume, values.remember_volume);
		set_checked(m_limiter, values.limiter);

		std::wstring languages;
		for (const std::string& language : values.audio_languages)
			languages += (languages.empty() ? L"" : L", ") + from_utf8(language);
		SetWindowTextW(m_languages, languages.c_str());
	}

	void store(settings& values) const override {
		int device = selected(m_device);
		values.audio_device = device >= 0 && size_t(device) < m_device_ids.size() ? m_device_ids[size_t(device)] : L"";
		values.audio_buffer = number(m_buffer);
		values.volume_step = number(m_volume_step);
		values.remember_volume = checked(m_remember_volume);
		values.limiter = checked(m_limiter);

		// Commas and spaces separate the languages
		values.audio_languages.clear();
		std::wstring language;
		for (wchar_t c : window_text(m_languages) + L",") {
			if (c == L',' || std::iswspace(c)) {
				if (!language.empty())
					values.audio_languages.push_back(to_utf8(language));
				language.clear();
			} else {
				language += c;
			}
		}
	}

private:
	option_rows m_rows;
	std::vector<std::wstring> m_device_ids; // in the order of the device list
	HWND m_device = nullptr;
	HWND m_buffer = nullptr;
	HWND m_volume_step = nullptr;
	HWND m_remember_volume = nullptr;
	HWND m_limiter = nullptr;
	HWND m_languages = nullptr;
};

}

std::unique_ptr<options_page> make_audio_page() {
	return std::make_unique<audio_page>();
}

}
