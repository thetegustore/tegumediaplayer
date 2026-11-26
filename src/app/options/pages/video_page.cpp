// Options for how video is decoded and shown

#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr choice_item<upscale_filter> upscale_filters[] = {
	{upscale_filter::catmull_rom, str::video_page::catmull_rom},
	{upscale_filter::bilinear, str::video_page::bilinear},
	{upscale_filter::nearest, str::video_page::nearest},
};

class video_page final : public options_page {
public:
	std::string_view id() const override { return "video"; }
	std::wstring_view title() const override { return ui_string(str::video_page::title); }

	void create(HWND window) override {
		namespace s = str::video_page;
		m_rows.create(window);
		m_rows.add_heading(ui_string(s::scaling_heading).data());
		m_upscale = m_rows.add_choice(ui_string(s::upscale_label).data(), choice_names(upscale_filters));
		m_rows.add_heading(ui_string(s::hdr_heading).data());
		m_sdr_white = m_rows.add_number(ui_string(s::sdr_white_label).data(), sdr_white_range, ui_string(s::nits_unit).data());
		m_hdr = m_rows.add_check(ui_string(s::hdr).data());
		m_hdr_brightness = m_rows.add_number(ui_string(s::hdr_brightness_label).data(), hdr_brightness_range, ui_string(s::percent_unit).data());
		m_rows.add_heading(ui_string(s::decoding_heading).data());
		m_hardware_decoding = m_rows.add_check(ui_string(s::hardware_decoding).data());
	}

	bool command(HWND control, UINT code) override {
		if (control != m_hdr || code != BN_CLICKED)
			return false;
		enable_hdr_brightness();
		return true;
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	void load(const settings& values) override {
		select_value(m_upscale, upscale_filters, values.video.upscale);
		set_number(m_sdr_white, values.video.sdr_white);
		set_checked(m_hdr, values.video.hdr);
		set_number(m_hdr_brightness, values.video.hdr_brightness);
		set_checked(m_hardware_decoding, values.hardware_decoding);
		enable_hdr_brightness();
	}

	void store(settings& values) const override {
		values.video.upscale = selected_value(m_upscale, upscale_filters);
		values.video.sdr_white = number(m_sdr_white);
		values.video.hdr = checked(m_hdr);
		values.video.hdr_brightness = number(m_hdr_brightness);
		values.hardware_decoding = checked(m_hardware_decoding);
	}

private:
	// The brightness counts only when HDR video shows in HDR
	void enable_hdr_brightness() { m_rows.enable(m_hdr_brightness, checked(m_hdr)); }

	option_rows m_rows;
	HWND m_hdr_brightness = nullptr;
	HWND m_upscale = nullptr;
	HWND m_sdr_white = nullptr;
	HWND m_hdr = nullptr;
	HWND m_hardware_decoding = nullptr;
};

}

std::unique_ptr<options_page> make_video_page() {
	return std::make_unique<video_page>();
}

}
