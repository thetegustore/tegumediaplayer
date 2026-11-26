// Options for the player as a whole, such as what its window shows and what it remembers

#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr choice_item<duration_display> durations[] = {
	{duration_display::total, str::general_page::total_length},
	{duration_display::remaining, str::general_page::time_remaining},
};

constexpr choice_item<color_mode> themes[] = {
	{color_mode::system, str::general_page::system_theme},
	{color_mode::light, str::general_page::light_theme},
	{color_mode::dark, str::general_page::dark_theme},
};

class general_page final : public options_page {
public:
	std::string_view id() const override { return "general"; }
	std::wstring_view title() const override { return ui_string(str::general_page::title); }

	void create(HWND window) override {
		namespace s = str::general_page;
		m_rows.create(window);
		m_rows.add_heading(ui_string(s::interface_heading).data());
		m_duration = m_rows.add_choice(ui_string(s::duration_label).data(), choice_names(durations));
		m_remember_window = m_rows.add_check(ui_string(s::remember_window).data());
		m_theme = m_rows.add_choice(ui_string(s::theme_label).data(), choice_names(themes));
		m_rows.add_heading(ui_string(s::files_heading).data());
		m_single_instance = m_rows.add_check(ui_string(s::single_instance).data());
		m_rows.add_heading(ui_string(s::updates_heading).data());
		m_check_for_updates = m_rows.add_check(ui_string(s::check_for_updates).data());
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	void load(const settings& values) override {
		select_value(m_duration, durations, values.duration);
		set_checked(m_remember_window, values.remember_window);
		set_checked(m_single_instance, values.single_instance);
		select_value(m_theme, themes, values.theme);
		set_checked(m_check_for_updates, values.check_for_updates);
	}

	void store(settings& values) const override {
		values.duration = selected_value(m_duration, durations);
		values.remember_window = checked(m_remember_window);
		values.single_instance = checked(m_single_instance);
		values.theme = selected_value(m_theme, themes);
		values.check_for_updates = checked(m_check_for_updates);
	}

private:
	option_rows m_rows;
	HWND m_duration = nullptr;
	HWND m_remember_window = nullptr;
	HWND m_single_instance = nullptr;
	HWND m_theme = nullptr;
	HWND m_check_for_updates = nullptr;
};

}

std::unique_ptr<options_page> make_general_page() {
	return std::make_unique<general_page>();
}

}
