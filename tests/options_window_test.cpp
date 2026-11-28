// The options window: which page it opens on, choosing a category, changes that take effect at
// once, saving, how closing without Save puts the settings back, the pages made for plugins,
// scrolling a tall page, and the input it leaves alone. The window stays hidden and gets its
// messages sent directly.

#include "app/options/options_window.hpp"
#include "app/window_text.hpp"
#include "audio/audio_devices.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <commctrl.h>
#include <objbase.h>

#include "support/check.hpp"
#include "support/run.hpp"

#include <string>

using namespace tegu;

namespace {

// An options window over a hidden owner, recording its callbacks
struct fixture {
	HWND owner = nullptr;
	options_window window;
	int changes = 0;
	settings changed; // the last change
	int saves = 0;
	settings saved;
	int closes = 0;

	explicit fixture(const settings& values = {}) {
		owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		options_window::callbacks cb;
		cb.change = [this](const settings& s) {
			changes++;
			changed = s;
		};
		cb.save = [this](const settings& s) {
			saves++;
			saved = s;
		};
		cb.closed = [this] { closes++; };
		window.create(GetModuleHandleW(nullptr), owner, values, plugins, std::move(cb));
	}

	// Two plugins for the Plugins page, of which OpenMPT has a setting of each type
	static plugin_description plugin(const wchar_t* file, const char* name, msg::role_kind role) {
		plugin_description p;
		p.path = std::filesystem::path(L"C:\\plugins") / file;
		p.name = name;
		p.version = "1.0";
		p.roles = {role};
		if (role == msg::plays_files)
			p.extensions = {"xm"};
		return p;
	}
	// Its page ends with a group of more toggles than fit, so it scrolls
	static constexpr int quirk_count = 20;
	static plugin_description openmpt() {
		plugin_description p = plugin(L"openmpt.dll", "OpenMPT", msg::plays_files);
		auto setting = [](const char* id, const char* label, msg::setting_kind kind, value_type type, const char* default_value) {
			plugin_setting s;
			s.id = id;
			s.label = label;
			s.kind = kind;
			s.type = type;
			s.default_value = default_value;
			return s;
		};
		plugin_setting separation = setting("separation", "Stereo separation", msg::number, value_type::number, "100");
		separation.maximum = 200;
		separation.step = 5;
		plugin_setting filter = setting("filter", "Filter", msg::choice, value_type::integer, "2");
		filter.choices = {"None", "Linear", "Cubic"};
		plugin_setting soundfont = setting("soundfont", "Soundfont", msg::file, value_type::text, "");
		soundfont.filter_name = "Soundfonts";
		soundfont.filter_patterns = "*.sf2";
		p.settings.settings = {
			setting("interpolate", "Interpolate", msg::toggle, value_type::boolean, "1"),
			separation,
			filter,
			setting("label", "Label", msg::text, value_type::text, "plain"),
			soundfont,
			setting("", "A label", msg::label, value_type::boolean, ""),
			setting("", "Compatibility", msg::group, value_type::boolean, ""),
		};
		for (int i = 0; i < quirk_count; i++)
			p.settings.settings.push_back(setting(("quirk" + std::to_string(i)).c_str(), ("Quirk " + std::to_string(i)).c_str(), msg::toggle, value_type::boolean, "0"));
		p.settings.settings.push_back(setting("", "", msg::group_end, value_type::boolean, ""));
		return p;
	}

	// A control's place in the page area
	RECT place_of(HWND control) const {
		RECT r;
		GetWindowRect(control, &r);
		MapWindowPoints(nullptr, window.page_area(), reinterpret_cast<POINT*>(&r), 2);
		return r;
	}

	SCROLLINFO page_scroll() const {
		SCROLLINFO info = {sizeof(info), SIF_ALL};
		GetScrollInfo(window.page_area(), SB_VERT, &info);
		return info;
	}
	std::vector<plugin_description> plugins = {openmpt(), chiptune()};

	// A visualizer that also encodes, and has a role of a newer player
	static plugin_description chiptune() {
		plugin_description p = plugin(L"chiptune.dll", "Chiptune", msg::visualizer);
		p.roles.push_back(msg::encodes);
		p.roles.push_back(1000);
		return p;
	}

	// The control right after its label
	HWND control_after(const wchar_t* label) const { return GetWindow(FindWindowExW(window.page_area(), nullptr, L"STATIC", label), GW_HWNDNEXT); }
	HWND control_after(string_id label) const { return control_after(ui_string(label).data()); }

	// The control made for a plugin setting, right after the setting's label
	HWND setting_control(const wchar_t* setting) const { return control_after(setting); }

	// The Plugins page's list views: the plugins first, then the remembered files
	HWND list_view(int index) const {
		HWND found = nullptr;
		for (int i = 0; i <= index; i++)
			found = FindWindowExW(window.page_area(), found, WC_LISTVIEWW, nullptr);
		return found;
	}

	// Ticks or clears a plugin's check box, which the list view tells the window about as a click would
	void check(int row, bool on) { ListView_SetCheckState(list_view(0), row, on); }

	std::wstring cell(HWND list, int row, int column) const {
		wchar_t text[128] = {};
		ListView_GetItemText(list, row, column, text, int(std::size(text)));
		return text;
	}

	// Shows the time left right of the seek bar, through the General page's first combo box
	void choose_remaining_time() {
		SendMessageW(duration_box(), CB_SETCURSEL, 1, 0);
		send(WM_COMMAND, MAKEWPARAM(0, CBN_SELCHANGE), reinterpret_cast<LPARAM>(duration_box()));
	}

	~fixture() { DestroyWindow(owner); }

	LRESULT send(UINT msg, WPARAM wp = 0, LPARAM lp = 0) { return SendMessageW(window.hwnd(), msg, wp, lp); }

	void choose(int index) {
		HWND list = GetDlgItem(window.hwnd(), options_window::category_list_id);
		SendMessageW(list, LB_SETCURSEL, index, 0);
		send(WM_COMMAND, MAKEWPARAM(options_window::category_list_id, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list));
	}

	// The first combo box, on the General page, which picks what the control bar shows for the
	// duration
	HWND duration_box() const { return FindWindowExW(window.page_area(), nullptr, L"COMBOBOX", nullptr); }

	std::wstring heading() const {
		wchar_t text[64] = {};
		GetDlgItemTextW(window.hwnd(), options_window::heading_id, text, int(std::size(text)));
		return text;
	}
};

void opens_on_the_first_page() {
	fixture f;
	CHECK(f.window.current_page() == "general");
	CHECK(f.heading() == ui_string(str::general_page::title));
	CHECK(!IsWindowVisible(f.window.hwnd()));
	CHECK(f.changes == 0); // loading the settings isn't a change
}

void choosing_a_category_shows_its_page() {
	fixture f;
	f.choose(4);
	CHECK(f.window.current_page() == "audio");
	CHECK(f.heading() == ui_string(str::audio_page::title));
	CHECK(f.changes == 0 && f.saves == 0 && f.closes == 0);
}

void a_change_takes_effect_at_once() {
	fixture f;
	f.choose_remaining_time();
	CHECK(f.changes == 1 && f.changed.duration == duration_display::remaining);
	CHECK(f.saves == 0 && f.closes == 0);
}

void save_keeps_the_changes_then_closes() {
	fixture f;
	f.choose_remaining_time();
	f.send(WM_COMMAND, IDOK);
	CHECK(f.saves == 1 && f.saved.duration == duration_display::remaining);
	CHECK(f.changes == 1);
	CHECK(f.closes == 1);
	CHECK(!f.window.hwnd());
}

void cancel_and_the_close_box_put_the_settings_back() {
	for (bool box : {false, true}) {
		fixture f;
		f.choose_remaining_time();
		if (box)
			f.send(WM_CLOSE);
		else
			f.send(WM_COMMAND, IDCANCEL);
		CHECK(f.changes == 2 && f.changed == settings{});
		CHECK(f.saves == 0);
		CHECK(f.closes == 1);
	}
}

void enter_is_save() {
	fixture f;
	CHECK(f.send(DM_GETDEFID) == MAKELRESULT(IDOK, DC_HASDEFID));
}

void other_input_is_left_alone() {
	fixture f;
	f.choose(3);
	f.send(WM_KEYDOWN, VK_SPACE);
	f.send(WM_CHAR, 'x');
	f.send(WM_COMMAND, 999);
	HWND list = GetDlgItem(f.window.hwnd(), options_window::category_list_id);
	f.send(WM_COMMAND, MAKEWPARAM(options_window::category_list_id, LBN_DBLCLK), reinterpret_cast<LPARAM>(list));
	CHECK(f.window.current_page() == "video");
	CHECK(f.changes == 0 && f.saves == 0 && f.closes == 0);
	CHECK(IsWindow(f.window.hwnd()));
}

// The first device is the default, named after the device Windows plays to now
void the_default_device_shows_its_name() {
	fixture f;
	HWND devices = f.control_after(str::audio_page::device_label);
	CHECK(devices && GetParent(devices) == f.window.page_area());
	wchar_t first[256] = {};
	SendMessageW(devices, CB_GETLBTEXT, 0, reinterpret_cast<LPARAM>(first));
	std::optional<audio_device> device = default_audio_device();
	CHECK(first == (device ? format_ui_string(str::audio_page::default_device, device->name) : std::wstring(ui_string(str::audio_page::default_device_unknown))));

	HWND layouts = f.control_after(str::audio_page::speaker_layout_label);
	CHECK(layouts && GetParent(layouts) == f.window.page_area());
	wchar_t first_layout[256] = {};
	SendMessageW(layouts, CB_GETLBTEXT, 0, reinterpret_cast<LPARAM>(first_layout));
	bool has_layout = device && !device->layout.empty();
	CHECK(first_layout == (has_layout ? format_ui_string(str::audio_page::speaker_layout_default, from_utf8(device->layout)) : std::wstring(ui_string(str::audio_page::speaker_layout_default_unknown))));
}

void language_help_is_a_question_mark_with_a_tooltip() {
	fixture f;
	HWND help = nullptr;
	for (HWND c = GetWindow(f.window.page_area(), GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
		wchar_t name[16] = {};
		GetClassNameW(c, name, int(std::size(name)));
		if (_wcsicmp(name, L"Static") == 0 && (GetWindowLongW(c, GWL_STYLE) & SS_TYPEMASK) == SS_ICON)
			help = c;
	}
	CHECK(help && SendMessageW(help, STM_GETICON, 0, 0) != 0);

	struct search {
		HWND owner;
		HWND tooltip;
	} found = {f.window.hwnd(), nullptr};
	EnumThreadWindows(GetCurrentThreadId(), [](HWND popup, LPARAM lp) {
		auto* s = reinterpret_cast<search*>(lp);
		wchar_t name[64] = {};
		GetClassNameW(popup, name, int(std::size(name)));
		if (GetWindow(popup, GW_OWNER) == s->owner && std::wstring(name) == TOOLTIPS_CLASSW)
			s->tooltip = popup;
		return TRUE;
	}, reinterpret_cast<LPARAM>(&found));
	CHECK(found.tooltip != nullptr);

	wchar_t text[512] = {};
	TTTOOLINFOW tool = {sizeof(tool)};
	tool.hwnd = f.window.page_area();
	tool.uId = reinterpret_cast<UINT_PTR>(help);
	tool.lpszText = text;
	SendMessageW(found.tooltip, TTM_GETTEXTW, std::size(text), reinterpret_cast<LPARAM>(&tool));
	CHECK(std::wstring(text) == ui_string(str::audio_page::languages_help));
}

void plugins_page_lists_plugins_and_remembered_files() {
	settings values;
	values.disabled_plugins = {"chiptune", "gone"};
	values.file_handlers = {{"xm", "openmpt"}, {"mod", "gone"}};
	fixture f(values);
	HWND plugins = f.list_view(0);
	HWND files = f.list_view(1);
	CHECK(ListView_GetItemCount(plugins) == 2);
	CHECK(f.cell(plugins, 0, 0) == L"OpenMPT" && f.cell(plugins, 0, 2) == ui_string(str::plugins_page::input_role) && f.cell(plugins, 0, 3) == L"xm");
	std::wstring roles = std::wstring(ui_string(str::plugins_page::visualizer_role)) + std::wstring(ui_string(str::common::list_separator)) + std::wstring(ui_string(str::plugins_page::encoder_role));
	CHECK(f.cell(plugins, 1, 2) == roles && f.cell(plugins, 1, 3).empty());
	CHECK(ListView_GetCheckState(plugins, 0) && !ListView_GetCheckState(plugins, 1));
	CHECK(ListView_GetItemCount(files) == 2);
	CHECK(f.cell(files, 0, 0) == L".xm" && f.cell(files, 0, 1) == L"OpenMPT");
	CHECK(f.cell(files, 1, 1) == L"gone"); // a plugin the player didn't find shows its ID
	CHECK(f.changes == 0);

	// A plugin the player didn't find stays turned off
	f.send(WM_COMMAND, IDOK);
	CHECK((f.saved.disabled_plugins == std::vector<std::string>{"gone", "chiptune"}));
	CHECK(f.saved.file_handlers == values.file_handlers);
}

void turning_a_plugin_off_takes_effect_at_once() {
	fixture f;
	f.check(0, false);
	CHECK(f.changes == 1 && (f.changed.disabled_plugins == std::vector<std::string>{"openmpt"}));
}

void forget_drops_a_remembered_file() {
	settings values;
	values.file_handlers = {{"xm", "openmpt"}, {"mod", "chiptune"}};
	fixture f(values);
	ListView_SetItemState(f.list_view(1), 0, LVIS_SELECTED, LVIS_SELECTED);
	HWND forget = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", ui_string(str::plugins_page::forget).data());
	f.send(WM_COMMAND, MAKEWPARAM(0, BN_CLICKED), reinterpret_cast<LPARAM>(forget));
	CHECK(f.changes == 1);
	CHECK((f.changed.file_handlers == std::vector<remembered_handler>{{"mod", "chiptune"}}));
}

void a_plugins_settings_get_a_page_under_plugins() {
	fixture f;
	HWND list = GetDlgItem(f.window.hwnd(), options_window::category_list_id);
	CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == 7); // Chiptune has no settings, and no page
	wchar_t text[64] = {};
	SendMessageW(list, LB_GETTEXT, 6, reinterpret_cast<LPARAM>(text));
	CHECK(std::wstring(text) == L"    OpenMPT");
	f.choose(6);
	CHECK(f.window.current_page() == "plugin:openmpt");
	CHECK(f.heading() == L"OpenMPT");
	CHECK(f.changes == 0);
}

void a_plugin_page_shows_the_values_or_the_defaults() {
	settings values;
	values.plugin_settings = {{"openmpt", {{"filter", "0"}, {"label", "mine"}}}};
	fixture f(values);
	HWND interpolate = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", L"Interpolate");
	CHECK(SendMessageW(interpolate, BM_GETCHECK, 0, 0) == BST_CHECKED);
	CHECK(window_text(f.setting_control(L"Stereo separation")) == L"100");
	CHECK(SendMessageW(f.setting_control(L"Filter"), CB_GETCURSEL, 0, 0) == 0);
	CHECK(window_text(f.setting_control(L"Label")) == L"mine");
	CHECK(window_text(f.setting_control(L"Soundfont")).empty());
	CHECK(FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", ui_string(str::option_rows::browse).data()) != nullptr);
}

void a_plugin_setting_takes_effect_at_once() {
	fixture f;
	HWND interpolate = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", L"Interpolate");
	SendMessageW(interpolate, BM_SETCHECK, BST_UNCHECKED, 0);
	f.send(WM_COMMAND, MAKEWPARAM(0, BN_CLICKED), reinterpret_cast<LPARAM>(interpolate));
	CHECK(f.changes == 1 && f.changed.plugin_settings == (std::map<std::string, plugin_setting_values>{{"openmpt", {{"interpolate", "0"}}}}));

	// Back at the default, the plugin keeps no value of its own
	SendMessageW(interpolate, BM_SETCHECK, BST_CHECKED, 0);
	f.send(WM_COMMAND, MAKEWPARAM(0, BN_CLICKED), reinterpret_cast<LPARAM>(interpolate));
	CHECK(f.changes == 2 && f.changed.plugin_settings.empty());
}

// An option that another one leaves without effect grays out, and comes back with it: the ReplayGain
// values while ReplayGain is off, and the filter length of a resampler without a filter
void options_another_leaves_without_effect_gray_out() {
	fixture f;
	auto pick = [&](string_id label, int index) {
		HWND box = f.control_after(label);
		SendMessageW(box, CB_SETCURSEL, WPARAM(index), 0);
		f.send(WM_COMMAND, MAKEWPARAM(0, CBN_SELCHANGE), reinterpret_cast<LPARAM>(box));
	};
	HWND preamp = f.control_after(str::audio_page::preamp_label);
	HWND untagged = f.control_after(str::audio_page::untagged_gain_label);
	HWND filter = f.control_after(str::audio_page::filter_length_label);
	CHECK(!IsWindowEnabled(preamp) && !IsWindowEnabled(untagged));
	pick(str::audio_page::replay_gain_label, 1);
	CHECK(IsWindowEnabled(preamp) && IsWindowEnabled(untagged));

	CHECK(IsWindowEnabled(filter));
	pick(str::audio_page::resampler_label, 1);
	CHECK(!IsWindowEnabled(filter));
	pick(str::audio_page::resampler_label, 0);
	CHECK(IsWindowEnabled(filter));
}

void the_arrows_step_a_number_within_its_range() {
	fixture f;
	HWND box = f.setting_control(L"Stereo separation");
	HWND arrows = GetWindow(box, GW_HWNDNEXT);
	auto step = [&](int delta) {
		NMUPDOWN change = {{arrows, 0, UDN_DELTAPOS}, 1, delta};
		return f.send(WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&change));
	};
	CHECK(step(1) != 0); // the arrows keep their own position
	CHECK(window_text(box) == L"105");
	CHECK(f.changed.plugin_settings["openmpt"]["separation"] == "105");

	SetWindowTextW(box, L"197");
	step(1);
	CHECK(window_text(box) == L"200");
	step(1);
	CHECK(window_text(box) == L"200");
}

void a_group_indents_its_settings_under_a_heading() {
	fixture f;
	HWND heading = FindWindowExW(f.window.page_area(), nullptr, L"STATIC", L"Compatibility");
	HWND quirk = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", L"Quirk 0");
	HWND interpolate = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", L"Interpolate");
	CHECK(heading && quirk && interpolate);
	CHECK(f.place_of(quirk).left > f.place_of(heading).left);
	CHECK(f.place_of(heading).left == f.place_of(interpolate).left);
	CHECK(f.place_of(quirk).top > f.place_of(heading).bottom);
}

void a_label_shows_among_the_settings_and_holds_no_value() {
	fixture f;
	CHECK(FindWindowExW(f.window.page_area(), nullptr, L"STATIC", L"A label") != nullptr);
	f.send(WM_COMMAND, IDOK);
	CHECK(f.saved.plugin_settings.empty());
}

void a_setting_in_a_group_changes_as_others_do() {
	fixture f;
	HWND quirk = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", L"Quirk 3");
	SendMessageW(quirk, BM_SETCHECK, BST_CHECKED, 0);
	f.send(WM_COMMAND, MAKEWPARAM(0, BN_CLICKED), reinterpret_cast<LPARAM>(quirk));
	CHECK(f.changed.plugin_settings == (std::map<std::string, plugin_setting_values>{{"openmpt", {{"quirk3", "1"}}}}));
}

void a_tall_page_scrolls() {
	fixture f;
	f.choose(6);
	SCROLLINFO info = f.page_scroll();
	CHECK(info.nMax + 1 > int(info.nPage) && info.nPos == 0);
	RECT area;
	GetClientRect(f.window.page_area(), &area);
	HWND last = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", (L"Quirk " + std::to_wstring(fixture::quirk_count - 1)).c_str());
	HWND first = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", L"Interpolate");
	CHECK(f.place_of(last).bottom > area.bottom);

	// At the bottom, the last setting shows and the first has gone up out of sight
	SendMessageW(f.window.page_area(), WM_VSCROLL, SB_BOTTOM, 0);
	CHECK(f.page_scroll().nPos > 0);
	CHECK(f.place_of(last).bottom <= area.bottom);
	CHECK(f.place_of(first).bottom <= 0);
	CHECK(f.changes == 0);

	// Another page starts at its top, and so does this one when it shows again
	f.choose(0);
	f.choose(6);
	CHECK(f.page_scroll().nPos == 0);
	CHECK(f.place_of(first).top >= 0);
}

void the_focus_scrolls_its_control_into_view() {
	fixture f;
	f.choose(6);
	HWND last = FindWindowExW(f.window.page_area(), nullptr, L"BUTTON", (L"Quirk " + std::to_wstring(fixture::quirk_count - 1)).c_str());
	SetFocus(last);
	RECT area;
	GetClientRect(f.window.page_area(), &area);
	CHECK(f.page_scroll().nPos > 0);
	CHECK(f.place_of(last).top >= 0 && f.place_of(last).bottom <= area.bottom);
	CHECK(f.changes == 0);
}

void the_wheel_scrolls_a_tall_page() {
	fixture f;
	f.choose(6);
	SendMessageW(f.window.page_area(), WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
	CHECK(f.page_scroll().nPos > 0);
	SendMessageW(f.window.page_area(), WM_MOUSEWHEEL, MAKEWPARAM(0, 10 * WHEEL_DELTA), 0);
	CHECK(f.page_scroll().nPos == 0);
}

void a_page_that_fits_does_not_scroll() {
	fixture f;
	SCROLLINFO info = f.page_scroll();
	CHECK(info.nMax + 1 <= int(info.nPage));
	SendMessageW(f.window.page_area(), WM_VSCROLL, SB_BOTTOM, 0);
	CHECK(f.page_scroll().nPos == 0);
}

void save_keeps_every_setting() {
	settings values;
	values.duration = duration_display::remaining;
	values.remember_window = false;
	values.single_instance = true;
	values.theme = color_mode::light;
	values.check_for_updates = false;
	values.seek_step = 10;
	values.seek_step_long = 120;
	values.wheel = wheel_action::seek;
	values.resume = true;
	values.pause_minimized = true;
	values.opening = open_action::add;
	values.video = {upscale_filter::nearest, 300, false, 60};
	values.audio_device = L"{0.0.0.00000000}.{a device that isn't plugged in}";
	values.stream_buffer = 500;
	values.volume_step = 2;
	values.remember_volume = false;
	values.limiter = false;
	values.exclusive_mode = true;
	values.audio_delay = 120;
	values.conversion = {resampler_kind::linear, 48, false, {downmix_factor(-1.5), downmix_factor(-9), downmix_factor(-6), 0}, "5.1(side)", true, upmix_mode::copy, 100, -40, true, true, L"C:\\hrtf\\custom.sofa", crossfeed_level::jmeier};
	values.replay_gain = {replay_gain_mode::album, 6, -8, false};
	values.audio_languages = {"jpn", "eng"};
	values.disabled_plugins = {"chiptune"};
	values.file_handlers = {{"xm", "openmpt"}};
	values.plugin_settings = {{"openmpt", {{"label", "mine"}}}, {"gone", {{"x", "1"}}}};
	fixture f(values);
	f.send(WM_COMMAND, IDOK);
	CHECK(f.saves == 1 && f.saved == values);
	CHECK(f.changes == 0);
}

void destroying_the_object_is_not_a_close() {
	int calls = 0;
	HWND owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		options_window window;
		options_window::callbacks cb;
		cb.change = [&](const settings&) { calls++; };
		cb.closed = [&] { calls++; };
		window.create(GetModuleHandleW(nullptr), owner, {}, {}, std::move(cb));
	}
	CHECK(calls == 0);
	DestroyWindow(owner);
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// The audio page lists the devices through COM, as the player's window thread does
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"opens_on_the_first_page", opens_on_the_first_page},
		{"choosing_a_category_shows_its_page", choosing_a_category_shows_its_page},
		{"a_change_takes_effect_at_once", a_change_takes_effect_at_once},
		{"save_keeps_the_changes_then_closes", save_keeps_the_changes_then_closes},
		{"cancel_and_the_close_box_put_the_settings_back", cancel_and_the_close_box_put_the_settings_back},
		{"enter_is_save", enter_is_save},
		{"other_input_is_left_alone", other_input_is_left_alone},
		{"the_default_device_shows_its_name", the_default_device_shows_its_name},
		{"language_help_is_a_question_mark_with_a_tooltip", language_help_is_a_question_mark_with_a_tooltip},
		{"plugins_page_lists_plugins_and_remembered_files", plugins_page_lists_plugins_and_remembered_files},
		{"turning_a_plugin_off_takes_effect_at_once", turning_a_plugin_off_takes_effect_at_once},
		{"forget_drops_a_remembered_file", forget_drops_a_remembered_file},
		{"a_plugins_settings_get_a_page_under_plugins", a_plugins_settings_get_a_page_under_plugins},
		{"a_plugin_page_shows_the_values_or_the_defaults", a_plugin_page_shows_the_values_or_the_defaults},
		{"a_plugin_setting_takes_effect_at_once", a_plugin_setting_takes_effect_at_once},
		{"options_another_leaves_without_effect_gray_out", options_another_leaves_without_effect_gray_out},
		{"the_arrows_step_a_number_within_its_range", the_arrows_step_a_number_within_its_range},
		{"a_group_indents_its_settings_under_a_heading", a_group_indents_its_settings_under_a_heading},
		{"a_label_shows_among_the_settings_and_holds_no_value", a_label_shows_among_the_settings_and_holds_no_value},
		{"a_setting_in_a_group_changes_as_others_do", a_setting_in_a_group_changes_as_others_do},
		{"a_tall_page_scrolls", a_tall_page_scrolls},
		{"the_focus_scrolls_its_control_into_view", the_focus_scrolls_its_control_into_view},
		{"the_wheel_scrolls_a_tall_page", the_wheel_scrolls_a_tall_page},
		{"a_page_that_fits_does_not_scroll", a_page_that_fits_does_not_scroll},
		{"save_keeps_every_setting", save_keeps_every_setting},
		{"destroying_the_object_is_not_a_close", destroying_the_object_is_not_a_close},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
