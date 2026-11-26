// Options for what goes in the playlist

#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr choice_item<open_action> open_actions[] = {
	{open_action::replace, str::playlist_page::replace},
	{open_action::add, str::playlist_page::add},
};

class playlist_page final : public options_page {
public:
	std::string_view id() const override { return "playlist"; }
	std::wstring_view title() const override { return ui_string(str::playlist_page::title); }

	void create(HWND window) override {
		m_rows.create(window);
		m_opening = m_rows.add_choice(ui_string(str::playlist_page::opening_label).data(), choice_names(open_actions));
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	void load(const settings& values) override { select_value(m_opening, open_actions, values.opening); }
	void store(settings& values) const override { values.opening = selected_value(m_opening, open_actions); }

private:
	option_rows m_rows;
	HWND m_opening = nullptr;
};

}

std::unique_ptr<options_page> make_playlist_page() {
	return std::make_unique<playlist_page>();
}

}
