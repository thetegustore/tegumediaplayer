// Options for how files play, such as seeking and resuming

#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr choice_item<wheel_action> wheel_actions[] = {
	{wheel_action::volume, str::playback_page::wheel_volume},
	{wheel_action::seek, str::playback_page::wheel_seek},
};

class playback_page final : public options_page {
public:
	std::string_view id() const override { return "playback"; }
	std::wstring_view title() const override { return ui_string(str::playback_page::title); }

	void create(HWND window) override {
		namespace s = str::playback_page;
		m_rows.create(window);
		m_rows.add_heading(ui_string(s::controls_heading).data());
		m_seek_step = m_rows.add_number(ui_string(s::seek_step_label).data(), seek_step_range, ui_string(s::seconds_unit).data());
		m_seek_step_long = m_rows.add_number(ui_string(s::seek_step_long_label).data(), seek_step_range, ui_string(s::seconds_unit).data());
		m_wheel = m_rows.add_choice(ui_string(s::wheel_label).data(), choice_names(wheel_actions));
		m_rows.add_heading(ui_string(s::playing_heading).data());
		m_resume = m_rows.add_check(ui_string(s::resume).data());
		m_pause_minimized = m_rows.add_check(ui_string(s::pause_minimized).data());
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	void load(const settings& values) override {
		set_number(m_seek_step, values.seek_step);
		set_number(m_seek_step_long, values.seek_step_long);
		select_value(m_wheel, wheel_actions, values.wheel);
		set_checked(m_resume, values.resume);
		set_checked(m_pause_minimized, values.pause_minimized);
	}

	void store(settings& values) const override {
		values.seek_step = number(m_seek_step);
		values.seek_step_long = number(m_seek_step_long);
		values.wheel = selected_value(m_wheel, wheel_actions);
		values.resume = checked(m_resume);
		values.pause_minimized = checked(m_pause_minimized);
	}

private:
	option_rows m_rows;
	HWND m_seek_step = nullptr;
	HWND m_seek_step_long = nullptr;
	HWND m_wheel = nullptr;
	HWND m_resume = nullptr;
	HWND m_pause_minimized = nullptr;
};

}

std::unique_ptr<options_page> make_playback_page() {
	return std::make_unique<playback_page>();
}

}
