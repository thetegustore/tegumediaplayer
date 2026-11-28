// Options for how audio is played

#include "app/file_dialog.hpp"
#include "app/options/option_rows.hpp"
#include "app/options/options_pages.hpp"
#include "app/window_text.hpp"
#include "audio/audio_devices.hpp"
#include "audio/channel_mix.hpp"
#include "audio/crossfeed.hpp"
#include "audio/crossover.hpp"
#include "audio/hrtf.hpp"
#include "ui_strings.hpp"
#include "util/number_format.hpp"
#include "util/utf8.hpp"

#include <tegu/layouts.h>

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace tegu {

namespace {

constexpr choice_item<resampler_kind> resamplers[] = {
	{resampler_kind::sinc, str::audio_page::resampler_sinc},
	{resampler_kind::cubic, str::audio_page::resampler_cubic},
	{resampler_kind::linear, str::audio_page::resampler_linear},
	{resampler_kind::nearest, str::audio_page::resampler_nearest},
};

constexpr choice_item<upmix_mode> upmixes[] = {
	{upmix_mode::off, str::audio_page::upmix_off},
	{upmix_mode::copy, str::audio_page::upmix_copy},
	{upmix_mode::matrix, str::audio_page::upmix_matrix},
};

constexpr choice_item<replay_gain_mode> replay_gain_modes[] = {
	{replay_gain_mode::off, str::audio_page::replay_gain_off},
	{replay_gain_mode::track, str::audio_page::replay_gain_track},
	{replay_gain_mode::album, str::audio_page::replay_gain_album},
};

constexpr choice_item<crossfeed_level> crossfeeds[] = {
	{crossfeed_level::off, str::audio_page::crossfeed_off},
	{crossfeed_level::standard, str::audio_page::crossfeed_default},
	{crossfeed_level::cmoy, str::audio_page::crossfeed_cmoy},
	{crossfeed_level::jmeier, str::audio_page::crossfeed_jmeier},
};

// The steps of a downmix level, from 0 dB down, then off
std::vector<std::wstring> level_names() {
	std::vector<std::wstring> names;
	for (double decibels : downmix_level_steps)
		names.push_back(format_ui_string(str::audio_page::decibels, decimal_text(decibels, 1)));
	names.push_back(std::wstring(ui_string(str::audio_page::level_off)));
	return names;
}

// Chooses the step nearest the level's factor, or off for 0
void select_level(HWND list, double factor) {
	if (!(factor > 0)) {
		select(list, int(std::size(downmix_level_steps)));
		return;
	}
	double decibels = downmix_decibels(factor);
	auto nearest = std::ranges::min_element(downmix_level_steps, {}, [&](double step) { return std::fabs(step - decibels); });
	select(list, int(nearest - std::begin(downmix_level_steps)));
}

double selected_level(HWND list) {
	int index = selected(list);
	return index >= 0 && size_t(index) < std::size(downmix_level_steps) ? downmix_factor(downmix_level_steps[index]) : 0;
}

// Off, then the crossover frequencies in Hz
std::vector<std::wstring> crossover_names() {
	std::vector<std::wstring> names = {std::wstring(ui_string(str::audio_page::crossover_off))};
	for (int hz : crossover_steps)
		names.push_back(format_ui_string(str::audio_page::hertz, hz));
	return names;
}

void select_crossover(HWND list, int hz) {
	if (hz <= 0) {
		select(list, 0);
		return;
	}
	auto nearest = std::ranges::min_element(crossover_steps, {}, [&](int step) { return std::abs(step - hz); });
	select(list, 1 + int(nearest - std::begin(crossover_steps)));
}

int selected_crossover(HWND list) {
	int index = selected(list);
	return index >= 1 && size_t(index - 1) < std::size(crossover_steps) ? crossover_steps[index - 1] : 0;
}

class audio_page final : public options_page {
public:
	std::string_view id() const override { return "audio"; }
	std::wstring_view title() const override { return ui_string(str::audio_page::title); }

	void create(HWND window) override {
		namespace s = str::audio_page;
		m_window = window;

		// The default device comes first, named after the device Windows plays to now, and its ID is
		// empty
		std::optional<audio_device> default_device = default_audio_device();
		std::vector<std::wstring> names = {default_device ? format_ui_string(s::default_device, default_device->name) : std::wstring(ui_string(s::default_device_unknown))};
		m_device_ids = {L""};
		m_device_layouts = {default_device ? default_device->layout : std::string()};
		for (audio_device& d : audio_devices()) {
			names.push_back(std::move(d.name));
			m_device_ids.push_back(std::move(d.id));
			m_device_layouts.push_back(std::move(d.layout));
		}

		m_rows.create(window);
		m_rows.add_heading(ui_string(s::output_heading).data());
		m_device = m_rows.add_choice(ui_string(s::device_label).data(), names);
		m_buffer = m_rows.add_number(ui_string(s::buffer_label).data(), audio_buffer_range, ui_string(s::milliseconds_unit).data());
		m_stream_buffer = m_rows.add_number(ui_string(s::stream_buffer_label).data(), stream_buffer_range, ui_string(s::milliseconds_unit).data(), ui_string(s::stream_buffer_help).data());
		m_exclusive = m_rows.add_check(ui_string(s::exclusive_mode).data(), ui_string(s::exclusive_mode_help).data());
		m_spatial = m_rows.add_check(ui_string(s::spatial_sound).data(), ui_string(s::spatial_sound_help).data());
		m_delay = m_rows.add_number(ui_string(s::audio_delay_label).data(), audio_delay_range, ui_string(s::milliseconds_unit).data(), ui_string(s::audio_delay_help).data());
		m_rows.add_heading(ui_string(s::volume_heading).data());
		m_volume_step = m_rows.add_number(ui_string(s::step_label).data(), volume_step_range, ui_string(s::percent_unit).data());
		m_remember_volume = m_rows.add_check(ui_string(s::remember_volume).data());
		m_limiter = m_rows.add_check(ui_string(s::limiter).data());
		m_rows.add_heading(ui_string(s::speakers_heading).data());
		m_speaker_layout = m_rows.add_choice(ui_string(s::speaker_layout_label).data(), {}, ui_string(s::speaker_layout_help).data());
		std::vector<std::wstring> levels = level_names();
		m_center_level = m_rows.add_choice(ui_string(s::center_level).data(), levels, ui_string(s::levels_help).data());
		m_surround_level = m_rows.add_choice(ui_string(s::surround_level).data(), levels, ui_string(s::levels_help).data());
		m_height_level = m_rows.add_choice(ui_string(s::height_level).data(), levels, ui_string(s::levels_help).data());
		m_lfe_level = m_rows.add_choice(ui_string(s::lfe_level).data(), levels, ui_string(s::levels_help).data());
		m_prevent_clipping = m_rows.add_check(ui_string(s::prevent_clipping).data(), ui_string(s::prevent_clipping_help).data());
		m_upmix = m_rows.add_choice(ui_string(s::upmix_label).data(), choice_names(upmixes), ui_string(s::upmix_help).data());
		m_crossover = m_rows.add_choice(ui_string(s::crossover_label).data(), crossover_names(), ui_string(s::crossover_help).data());
		m_balance = m_rows.add_number(ui_string(s::balance_label).data(), balance_range, ui_string(s::percent_unit).data(), ui_string(s::balance_help).data());
		m_mono = m_rows.add_check(ui_string(s::mono).data(), ui_string(s::mono_help).data());
		m_rows.add_heading(ui_string(s::headphones_heading).data());
		m_virtualization = m_rows.add_check(ui_string(s::virtualization).data(), ui_string(s::virtualization_help).data());
		m_hrtf_path = m_rows.add_path(ui_string(s::hrtf_file_label).data(), m_hrtf_browse, ui_string(s::hrtf_file_help).data());
		m_crossfeed = m_rows.add_choice(ui_string(s::crossfeed_label).data(), choice_names(crossfeeds), ui_string(s::crossfeed_help).data());
		m_rows.add_heading(ui_string(s::levels_heading).data());
		m_replay_gain = m_rows.add_choice(ui_string(s::replay_gain_label).data(), choice_names(replay_gain_modes), ui_string(s::replay_gain_help).data());
		m_preamp = m_rows.add_number(ui_string(s::preamp_label).data(), replay_gain_range, ui_string(s::decibels_unit).data(), ui_string(s::preamp_help).data());
		m_untagged_gain = m_rows.add_number(ui_string(s::untagged_gain_label).data(), replay_gain_range, ui_string(s::decibels_unit).data(), ui_string(s::untagged_gain_help).data());
		m_replay_gain_clipping = m_rows.add_check(ui_string(s::limit_to_peak).data(), ui_string(s::replay_gain_clipping_help).data());
		m_rows.add_heading(ui_string(s::speed_heading).data());
		m_resampler = m_rows.add_choice(ui_string(s::resampler_label).data(), choice_names(resamplers), ui_string(s::resampler_help).data());
		m_filter_length = m_rows.add_number(ui_string(s::filter_length_label).data(), filter_length_range, ui_string(s::zero_crossings_unit).data());
		m_keep_pitch = m_rows.add_check(ui_string(s::keep_pitch).data(), ui_string(s::keep_pitch_help).data());
		m_rows.add_heading(ui_string(s::languages_heading).data());
		m_languages = m_rows.add_text(ui_string(s::languages_label).data(), ui_string(s::languages_help).data());
	}

	int layout(const RECT& area, HFONT font) override { return m_rows.layout(area, font); }
	void show(bool visible) override { m_rows.show(visible); }

	bool command(HWND control, UINT code) override {
		if (control == m_device && code == CBN_SELCHANGE) {
			fill_layouts(selected_layout());
			enable_rows();
			return true;
		}
		bool choice = control == m_speaker_layout || control == m_resampler || control == m_replay_gain;
		bool check = control == m_mono || control == m_exclusive || control == m_spatial;
		if ((choice && code == CBN_SELCHANGE) || (check && code == BN_CLICKED)) {
			enable_rows();
			return true;
		}
		if (control == m_hrtf_browse && code == BN_CLICKED) {
			std::optional<std::wstring> path = pick_file(m_window, std::wstring(ui_string(str::audio_page::hrtf_filter)), L"*.sofa");
			if (path) {
				std::string error;
				if (hrtf_set::validate_file(*path, error)) {
					SetWindowTextW(m_hrtf_path, path->c_str());
				} else {
					std::wstring msg = from_utf8(error);
					MessageBoxW(m_window, msg.c_str(), ui_string(str::audio_page::hrtf_error_title).data(), MB_OK | MB_ICONERROR);
				}
			}
			return true;
		}
		return false;
	}

	void load(const settings& values) override {
		// A device that isn't plugged in keeps its place in the list, so OK doesn't lose it. Its layout
		// is unknown until it is.
		auto it = std::find(m_device_ids.begin(), m_device_ids.end(), values.audio_device);
		if (it == m_device_ids.end()) {
			SendMessageW(m_device, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(ui_string(str::audio_page::device_not_connected).data()));
			it = m_device_ids.insert(m_device_ids.end(), values.audio_device);
			m_device_layouts.emplace_back();
		}
		select(m_device, int(it - m_device_ids.begin()));
		fill_layouts(values.conversion.speaker_layout);

		set_number(m_buffer, values.audio_buffer);
		set_number(m_stream_buffer, values.stream_buffer);
		set_checked(m_exclusive, values.exclusive_mode);
		set_checked(m_spatial, values.spatial_sound);
		set_number(m_delay, values.audio_delay);
		set_number(m_volume_step, values.volume_step);
		set_checked(m_remember_volume, values.remember_volume);
		set_checked(m_limiter, values.limiter);

		select_level(m_center_level, values.conversion.levels.center);
		select_level(m_surround_level, values.conversion.levels.surround);
		select_level(m_height_level, values.conversion.levels.height);
		select_level(m_lfe_level, values.conversion.levels.lfe);
		set_checked(m_prevent_clipping, values.conversion.prevent_clipping);
		select_value(m_upmix, upmixes, values.conversion.upmix);
		select_crossover(m_crossover, values.conversion.subwoofer_crossover);
		set_number(m_balance, values.conversion.balance);
		set_checked(m_mono, values.conversion.mono);

		set_checked(m_virtualization, values.conversion.headphone_virtualization);
		SetWindowTextW(m_hrtf_path, values.conversion.hrtf_path.c_str());
		select_value(m_crossfeed, crossfeeds, values.conversion.crossfeed);

		select_value(m_replay_gain, replay_gain_modes, values.replay_gain.mode);
		set_number(m_preamp, int(std::lround(values.replay_gain.preamp)));
		set_number(m_untagged_gain, int(std::lround(values.replay_gain.untagged_gain)));
		set_checked(m_replay_gain_clipping, values.replay_gain.prevent_clipping);

		select_value(m_resampler, resamplers, values.conversion.resampler);
		set_number(m_filter_length, values.conversion.zero_crossings);
		set_checked(m_keep_pitch, values.conversion.keep_pitch);
		enable_rows();

		std::wstring languages;
		for (const std::string& language : values.audio_languages)
			languages += (languages.empty() ? L"" : L", ") + from_utf8(language);
		SetWindowTextW(m_languages, languages.c_str());
	}

	void store(settings& values) const override {
		int device = selected(m_device);
		values.audio_device = device >= 0 && size_t(device) < m_device_ids.size() ? m_device_ids[size_t(device)] : L"";
		values.audio_buffer = number(m_buffer);
		values.stream_buffer = number(m_stream_buffer);
		values.exclusive_mode = checked(m_exclusive);
		values.spatial_sound = checked(m_spatial);
		values.audio_delay = number(m_delay);
		values.volume_step = number(m_volume_step);
		values.remember_volume = checked(m_remember_volume);
		values.limiter = checked(m_limiter);

		values.conversion.speaker_layout = selected_layout();
		values.conversion.levels.center = selected_level(m_center_level);
		values.conversion.levels.surround = selected_level(m_surround_level);
		values.conversion.levels.height = selected_level(m_height_level);
		values.conversion.levels.lfe = selected_level(m_lfe_level);
		values.conversion.prevent_clipping = checked(m_prevent_clipping);
		values.conversion.upmix = selected_value(m_upmix, upmixes);
		values.conversion.subwoofer_crossover = selected_crossover(m_crossover);
		values.conversion.balance = number(m_balance);
		values.conversion.mono = checked(m_mono);

		values.conversion.headphone_virtualization = checked(m_virtualization);
		values.conversion.hrtf_path = window_text(m_hrtf_path);
		values.conversion.crossfeed = selected_value(m_crossfeed, crossfeeds);

		values.replay_gain.mode = selected_value(m_replay_gain, replay_gain_modes);
		values.replay_gain.preamp = number(m_preamp);
		values.replay_gain.untagged_gain = number(m_untagged_gain);
		values.replay_gain.prevent_clipping = checked(m_replay_gain_clipping);

		values.conversion.resampler = selected_value(m_resampler, resamplers);
		values.conversion.zero_crossings = number(m_filter_length);
		values.conversion.keep_pitch = checked(m_keep_pitch);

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
	static std::wstring default_layout_label(std::string_view layout) {
		namespace s = str::audio_page;
		return layout.empty() ? std::wstring(ui_string(s::speaker_layout_default_unknown)) : format_ui_string(s::speaker_layout_default, from_utf8(layout));
	}

	// The name of the layout Windows reports for the device the list shows, or empty when it reports
	// none
	std::string_view device_layout_name() const {
		int device = selected(m_device);
		return device >= 0 && size_t(device) < m_device_layouts.size() ? std::string_view(m_device_layouts[size_t(device)]) : std::string_view();
	}

	// Default, named after the device's layout, then each named layout with no more channels than the
	// device has, as one with more is ignored. The layout to keep stays chosen when the list has it.
	void fill_layouts(std::string_view keep) {
		std::string_view device = device_layout_name();
		size_t channels = layout_of_name(device).size(); // 0 when Windows reports no layout
		SendMessageW(m_speaker_layout, CB_RESETCONTENT, 0, 0);
		std::wstring label = default_layout_label(device);
		SendMessageW(m_speaker_layout, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
		m_layout_ids = {""};
		for (const layouts::named_layout& l : layouts::named) {
			if (channels != 0 && l.speakers.size() > channels)
				continue;
			std::wstring name = from_utf8(l.name);
			SendMessageW(m_speaker_layout, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
			m_layout_ids.emplace_back(l.name);
		}
		auto it = std::find(m_layout_ids.begin(), m_layout_ids.end(), keep);
		select(m_speaker_layout, it != m_layout_ids.end() ? int(it - m_layout_ids.begin()) : 0);
	}

	std::string selected_layout() const {
		int index = selected(m_speaker_layout);
		return index >= 0 && size_t(index) < m_layout_ids.size() ? m_layout_ids[size_t(index)] : std::string();
	}

	// Grays out each option that the other options leave without effect. While neither the chosen
	// layout nor the device names the speakers, the options that depend on them stay on.
	void enable_rows() {
		// Exclusive mode leaves spatial sound out. Spatial sound renders for headphones itself, on
		// channels of its own, and asks for no buffer.
		bool spatial = checked(m_spatial) && !checked(m_exclusive);
		m_rows.enable(m_spatial, !checked(m_exclusive));
		m_rows.enable(m_buffer, !spatial);
		m_rows.enable(m_virtualization, !spatial);
		m_rows.enable(m_crossfeed, !spatial);

		speaker_layout speakers = layout_of_name(selected_layout());
		if (speakers.empty())
			speakers = layout_of_name(device_layout_name());
		bool known = !speakers.empty();
		bool mono = checked(m_mono);
		levels_in_use levels = known ? downmix_levels_in_use(speakers, mono) : levels_in_use{true, true, true, true};
		m_rows.enable(m_center_level, levels.center);
		m_rows.enable(m_surround_level, levels.surround);
		m_rows.enable(m_height_level, levels.height);
		m_rows.enable(m_lfe_level, levels.lfe);
		m_rows.enable(m_upmix, !known ? !mono : effective_upmix(layouts::stereo, speakers, upmix_mode::copy, mono) != upmix_mode::off);
		m_rows.enable(m_crossover, !known || subwoofer_crossover(speakers, 48000, min_crossover_hz).active());

		m_rows.enable(m_filter_length, selected_value(m_resampler, resamplers) == resampler_kind::sinc);

		bool replay_gain = selected_value(m_replay_gain, replay_gain_modes) != replay_gain_mode::off;
		m_rows.enable(m_preamp, replay_gain);
		m_rows.enable(m_untagged_gain, replay_gain);
		m_rows.enable(m_replay_gain_clipping, replay_gain);
	}

	HWND m_window = nullptr;
	option_rows m_rows;
	std::vector<std::wstring> m_device_ids;    // in the order of the device list
	std::vector<std::string> m_device_layouts; // reported layout of each entry in the device list
	std::vector<std::string> m_layout_ids;     // in the order of the speaker layout list
	HWND m_device = nullptr;
	HWND m_buffer = nullptr;
	HWND m_stream_buffer = nullptr;
	HWND m_exclusive = nullptr;
	HWND m_spatial = nullptr;
	HWND m_delay = nullptr;
	HWND m_volume_step = nullptr;
	HWND m_remember_volume = nullptr;
	HWND m_limiter = nullptr;
	HWND m_speaker_layout = nullptr;
	HWND m_center_level = nullptr;
	HWND m_surround_level = nullptr;
	HWND m_height_level = nullptr;
	HWND m_lfe_level = nullptr;
	HWND m_prevent_clipping = nullptr;
	HWND m_upmix = nullptr;
	HWND m_crossover = nullptr;
	HWND m_balance = nullptr;
	HWND m_mono = nullptr;
	HWND m_virtualization = nullptr;
	HWND m_hrtf_path = nullptr;
	HWND m_hrtf_browse = nullptr;
	HWND m_crossfeed = nullptr;
	HWND m_replay_gain = nullptr;
	HWND m_preamp = nullptr;
	HWND m_untagged_gain = nullptr;
	HWND m_replay_gain_clipping = nullptr;
	HWND m_resampler = nullptr;
	HWND m_filter_length = nullptr;
	HWND m_keep_pitch = nullptr;
	HWND m_languages = nullptr;
};

}

std::unique_ptr<options_page> make_audio_page() {
	return std::make_unique<audio_page>();
}

}
