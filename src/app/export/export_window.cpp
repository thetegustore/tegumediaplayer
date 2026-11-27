#include "app/export/export_window.hpp"

#include "app/file_dialog.hpp"
#include "app/owned_window.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "app/window_text.hpp"
#include "audio/speaker_layout.hpp"
#include "export/export_format.hpp"
#include "ui_strings.hpp"
#include "util/number_text.hpp"
#include "util/text_compare.hpp"
#include "util/utf8.hpp"

#include <tegu/layouts.h>

#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <span>

namespace tegu {

namespace {

namespace s = str::export_window;

constexpr wchar_t class_name[] = L"tegu_export_window";
constexpr UINT_PTR progress_timer = 1;
constexpr UINT progress_timer_ms = 100;
constexpr int progress_steps = 1000;

// Sizes in pixels at 96 DPI
constexpr int client_width = 560;
constexpr int client_height = 300;
constexpr int margin = 12;
constexpr int progress_height = 18;
constexpr int status_height = 22;
constexpr int button_width = 88;
constexpr int button_height = 26;
constexpr int gap = 8;

std::wstring quality_label(const plugin_encoder_format::quality& quality) {
	switch (quality.kind) {
	case msg::bit_depth:
		return quality.value == 32 ? std::wstring(ui_string(s::float_depth)) : format_ui_string(s::bit_depth, quality.value);
	case msg::bit_rate:
		return format_ui_string(s::bit_rate, quality.value);
	case msg::quality:
		return format_ui_string(s::quality_level, quality.value);
	case msg::lame_vbr:
		return format_ui_string(s::lame_vbr, quality.value);
	}
	return {};
}

// The source's choice, with what the source has when that's known
std::wstring source_text(const std::wstring& value) {
	return value.empty() ? std::wstring(ui_string(s::source)) : format_ui_string(s::source_value, value);
}

// A rate as the list shows it, with 0 for the source's
std::wstring rate_text(int rate, int source_rate) {
	if (rate == 0)
		return source_text(source_rate > 0 ? format_ui_string(s::hertz, source_rate) : std::wstring());
	return format_ui_string(s::hertz, rate);
}

// A layout by its name in tegu/layouts.h, in the words of the player for mono and stereo, or else by
// its speakers
std::wstring layout_text(std::span<const tegu_speaker> speakers) {
	std::string_view name = layout_name(speakers);
	if (name == "mono")
		return std::wstring(ui_string(s::mono));
	if (name == "stereo")
		return std::wstring(ui_string(s::stereo));
	return from_utf8(describe_layout(speakers));
}

// Binaural and downmix pairs carry stereo made for headphones or for a matrix decoder, which the
// channel mix doesn't make
bool mix_makes(std::span<const tegu_speaker> speakers) {
	return std::ranges::none_of(speakers, [](tegu_speaker s) {
		return s == TEGU_SPEAKER_BINAURAL_LEFT || s == TEGU_SPEAKER_BINAURAL_RIGHT || s == TEGU_SPEAKER_DOWNMIX_LEFT || s == TEGU_SPEAKER_DOWNMIX_RIGHT;
	});
}

// The path with the extension the format uses, where it ends in the extension of a format
std::wstring with_format_extension(const std::wstring& text, const export_format& format, std::span<const export_format> formats) {
	std::filesystem::path path(text);
	std::wstring extension = path.extension().wstring();
	if (extension.size() < 2)
		return text;
	for (const export_format& known : formats) {
		if (equal_ignoring_case(extension, file_extension(known.format))) {
			path.replace_extension(file_extension(format.format));
			return path.wstring();
		}
	}
	return text;
}

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
	std::error_code error;
	if (std::filesystem::equivalent(a, b, error))
		return true;
	return equal_ignoring_case(a.lexically_normal().wstring(), b.lexically_normal().wstring());
}

}

export_window::~export_window() {
	// Destroying the object isn't the user closing the window
	m_cb.closed = nullptr;
	m_job.reset();
	if (m_hwnd)
		DestroyWindow(m_hwnd);
	if (m_font)
		DeleteObject(m_font);
}

bool export_window::create(HINSTANCE instance, HWND owner, input values, callbacks cb) {
	m_instance = instance;
	m_input = std::move(values);
	m_cb = std::move(cb);

	register_owned_window_class(instance, class_name, member_window_proc<export_window, &export_window::handle>);
	m_hwnd = create_owned_window(instance, owner, class_name, ui_string(s::title).data(), {client_width, client_height}, this);
	if (!m_hwnd)
		return false;
	INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_PROGRESS_CLASS};
	InitCommonControlsEx(&controls);

	// The format, the file, and what the format takes
	m_rows.create(m_hwnd);
	std::vector<std::wstring> format_names;
	for (const export_format& format : m_input.formats)
		format_names.push_back(from_utf8(format.format.name));
	m_format = m_rows.add_choice(ui_string(s::format).data(), format_names);
	m_file = m_rows.add_path(ui_string(s::file).data(), m_browse);
	m_quality = m_rows.add_choice(ui_string(s::quality).data(), {}, ui_string(s::quality_help).data());
	m_rate = m_rows.add_editable_choice(ui_string(s::sample_rate).data(), {}, ui_string(s::sample_rate_help).data());
	m_channels = m_rows.add_choice(ui_string(s::channels).data(), {}, ui_string(s::channels_help).data());

	auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
		return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(intptr_t(id)), instance, nullptr);
	};
	m_progress = child(PROGRESS_CLASSW, nullptr, 0, progress_id);
	m_status = child(L"STATIC", nullptr, SS_LEFT | SS_NOPREFIX, status_id);
	m_export = child(L"BUTTON", ui_string(s::export_button).data(), WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK);
	m_cancel = child(L"BUTTON", ui_string(s::close).data(), WS_TABSTOP | BS_PUSHBUTTON, IDCANCEL);
	if (!m_progress || !m_status || !m_export || !m_cancel)
		return false;
	SendMessageW(m_progress, PBM_SETRANGE32, 0, progress_steps);

	// The last format the user exported to, or else the first
	const export_choices& last = m_input.choices;
	size_t format_index = 0;
	for (size_t i = 0; i < m_input.formats.size(); i++) {
		if (m_input.formats[i].format.id == last.format)
			format_index = i;
	}
	select(m_format, int(format_index));
	fill_format_lists(last);

	// Beside the file the audio comes from, unless the last export went to a folder
	std::filesystem::path source(m_input.source_path);
	std::filesystem::path folder = last.folder.empty() ? source.parent_path() : std::filesystem::path(last.folder);
	std::wstring name = source.stem().wstring() + file_extension(current_format().format);
	SetWindowTextW(m_file, (folder / name).c_str());

	update_fonts();
	m_rows.show(true);
	layout();
	return true;
}

void export_window::show() {
	show_owned_window(m_hwnd, m_export);
}

const export_format& export_window::current_format() const {
	const std::vector<export_format>& formats = m_input.formats;
	int index = selected(m_format);
	return formats[size_t(std::clamp(index, 0, int(formats.size()) - 1))];
}

void export_window::fill_format_lists(const export_choices& choices) {
	const plugin_encoder_format& format = current_format().format;
	m_listed_format = format.id;

	SendMessageW(m_quality, CB_RESETCONTENT, 0, 0);
	for (const plugin_encoder_format::quality& quality : format.qualities)
		SendMessageW(m_quality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(quality_label(quality).c_str()));
	auto remembered = choices.qualities.find(format.id);
	size_t quality = remembered != choices.qualities.end() && size_t(remembered->second) < format.qualities.size() ? size_t(remembered->second) : format.default_quality;
	select(m_quality, int(quality));

	SendMessageW(m_rate, CB_RESETCONTENT, 0, 0);
	m_rates = {0};
	for (int rate : export_sample_rates(format))
		m_rates.push_back(rate);
	int source_rate = m_input.source_format.sample_rate;
	for (int rate : m_rates)
		SendMessageW(m_rate, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(rate_text(rate, source_rate).c_str()));
	auto rate = std::find(m_rates.begin(), m_rates.end(), choices.sample_rate);
	if (rate != m_rates.end()) {
		select(m_rate, int(rate - m_rates.begin()));
	} else {
		// A rate the user typed for an earlier export
		select(m_rate, -1);
		SetWindowTextW(m_rate, rate_text(choices.sample_rate, source_rate).c_str());
	}

	// The source's speakers, then each layout the format holds
	SendMessageW(m_channels, CB_RESETCONTENT, 0, 0);
	const speaker_layout& source = m_input.source_format.speakers;
	m_layouts = {std::string_view()};
	for (const layouts::named_layout& l : layouts::named) {
		if (int(l.speakers.size()) <= format.max_channels && mix_makes(l.speakers))
			m_layouts.push_back(l.name);
	}
	for (std::string_view name : m_layouts) {
		std::wstring text = name.empty() ? source_text(source.empty() ? std::wstring() : layout_text(source)) : layout_text(layout_of_name(name));
		SendMessageW(m_channels, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
	}
	auto layout = std::find(m_layouts.begin(), m_layouts.end(), choices.layout);
	select(m_channels, layout == m_layouts.end() ? 0 : int(layout - m_layouts.begin()));
}

std::string export_window::shown_layout() const {
	return std::string(m_layouts[size_t(std::clamp(selected(m_channels), 0, int(m_layouts.size()) - 1))]);
}

// An item of the list, or a whole number of hertz the user typed, with the unit or without it.
// Nothing for other text.
std::optional<int> export_window::shown_rate() const {
	std::wstring text = window_text(m_rate);
	for (int rate : m_rates) {
		if (text == rate_text(rate, m_input.source_format.sample_rate))
			return rate;
	}
	std::wstring unit = format_ui_string(s::hertz, std::wstring());
	unit.erase(0, unit.find_first_not_of(L' '));
	if (!unit.empty() && text.size() >= unit.size() && equal_ignoring_case(std::wstring_view(text).substr(text.size() - unit.size()), unit))
		text.resize(text.size() - unit.size());
	std::optional<double> hertz = parse_editable_number(text);
	if (!hertz || *hertz < 1 || *hertz > std::numeric_limits<int>::max() || *hertz != std::floor(*hertz))
		return std::nullopt;
	return int(*hertz);
}

export_choices export_window::shown_choices() const {
	export_choices choices = m_input.choices;
	choices.format = current_format().format.id;
	choices.qualities[choices.format] = std::max(selected(m_quality), 0);
	choices.sample_rate = shown_rate().value_or(choices.sample_rate);
	choices.layout = shown_layout();
	return choices;
}

// Another format keeps the choices of the format shown before it, as far as they fit, and changes
// the extension of the file
void export_window::change_format() {
	// The lists still belong to the format before
	export_choices& choices = m_input.choices;
	choices.qualities[m_listed_format] = std::max(selected(m_quality), 0);
	choices.sample_rate = shown_rate().value_or(choices.sample_rate);
	choices.layout = shown_layout();
	fill_format_lists(choices);
	update_window_text(m_file, with_format_extension(window_text(m_file), current_format(), m_input.formats));
}

void export_window::browse() {
	const plugin_encoder_format& format = current_format().format;
	std::vector<save_type> types = {{from_utf8(format.name), from_utf8(format.extension)}};
	if (std::optional<std::wstring> path = pick_save_file(m_hwnd, types))
		SetWindowTextW(m_file, path->c_str());
}

void export_window::start() {
	const export_format& format = current_format();
	std::wstring text = window_text(m_file);
	if (text.empty()) {
		set_status(std::wstring(ui_string(s::no_file)));
		return;
	}
	if (!shown_rate()) {
		set_status(std::wstring(ui_string(s::bad_rate)));
		return;
	}
	std::filesystem::path path(text);
	if (!path.has_extension())
		path += file_extension(format.format);

	// The export reads the file it would replace
	if (same_file(path, m_input.source_path)) {
		set_status(std::wstring(ui_string(s::same_file)));
		return;
	}
	std::error_code error;
	if (std::filesystem::exists(path, error)) {
		std::wstring question = format_ui_string(s::replace, path.wstring());
		if (MessageBoxW(m_hwnd, question.c_str(), ui_string(s::title).data(), MB_YESNO | MB_ICONQUESTION) != IDYES)
			return;
	}

	export_choices choices = shown_choices();
	choices.folder = path.parent_path().wstring();
	m_input.choices = choices;
	if (m_cb.remember)
		m_cb.remember(choices);

	export_settings settings;
	settings.format = format;
	settings.quality = size_t(std::max(selected(m_quality), 0));
	settings.sample_rate = choices.sample_rate;
	settings.speakers = layout_of_name(choices.layout);
	m_target = path;
	HWND window = m_hwnd;
	m_job = std::make_unique<export_job>(m_input.source, settings, path, [window] { PostMessageW(window, finished_message, 0, 0); });
	set_busy(true);
	SendMessageW(m_progress, PBM_SETPOS, 0, 0);
	set_status(std::wstring(ui_string(s::exporting_unknown)));
	SetTimer(m_hwnd, progress_timer, progress_timer_ms, nullptr);
}

void export_window::finish() {
	if (!m_job)
		return;
	export_result result = m_job->result();
	m_job.reset();
	KillTimer(m_hwnd, progress_timer);
	set_busy(false);
	switch (result.status) {
	case export_status::done:
		SendMessageW(m_progress, PBM_SETPOS, progress_steps, 0);
		set_status(std::wstring(ui_string(s::done)));
		break;
	case export_status::canceled:
		SendMessageW(m_progress, PBM_SETPOS, 0, 0);
		set_status(std::wstring(ui_string(s::canceled)));
		break;
	case export_status::failed:
		SendMessageW(m_progress, PBM_SETPOS, 0, 0);
		set_status(format_ui_string(s::failed, from_utf8(result.error)));
		break;
	}
}

void export_window::update_progress() {
	if (!m_job)
		return;
	double fraction = m_job->fraction();
	if (std::isnan(fraction)) {
		set_status(std::wstring(ui_string(s::exporting_unknown)));
		return;
	}
	SendMessageW(m_progress, PBM_SETPOS, WPARAM(fraction * progress_steps), 0);
	set_status(format_ui_string(s::exporting, int(fraction * 100)));
}

void export_window::set_status(const std::wstring& text) {
	update_window_text(m_status, text);
}

// What the export reads and writes stays as it was until the export ends, and Cancel stops it
void export_window::set_busy(bool busy) {
	for (HWND control : {m_format, m_file, m_quality, m_rate, m_channels})
		m_rows.enable(control, !busy);
	EnableWindow(m_export, !busy);
	SetWindowTextW(m_cancel, ui_string(busy ? s::cancel : s::close).data());
}

void export_window::update_fonts() {
	if (m_font)
		DeleteObject(m_font);
	m_font = create_message_font(GetDpiForWindow(m_hwnd));
	for (HWND control : {m_status, m_export, m_cancel})
		SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
}

void export_window::layout() {
	RECT client;
	GetClientRect(m_hwnd, &client);
	auto px = [&](int pixels) { return dpi_scale(m_hwnd, pixels); };
	auto place = [](HWND c, int x, int y, int w, int h) { SetWindowPos(c, nullptr, x, y, std::max(0, w), std::max(0, h), SWP_NOZORDER | SWP_NOACTIVATE); };

	// The rows from the top, then the progress and its text, with the buttons in the bottom right corner
	RECT area = {px(margin), px(margin), client.right - px(margin), client.bottom};
	int bottom = m_rows.layout(area, m_font);
	int button_top = client.bottom - px(margin) - px(button_height);
	place(m_progress, px(margin), bottom + px(gap), client.right - 2 * px(margin), px(progress_height));
	place(m_status, px(margin), bottom + px(gap) + px(progress_height) + px(gap), client.right - 2 * px(margin), px(status_height));
	place(m_cancel, client.right - px(margin) - px(button_width), button_top, px(button_width), px(button_height));
	place(m_export, client.right - px(margin) - 2 * px(button_width) - px(gap), button_top, px(button_width), px(button_height));
}

LRESULT export_window::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (LRESULT themed; m_theme.handle(hwnd, msg, wp, lp, themed))
		return themed;

	switch (msg) {
	case WM_COMMAND: {
		auto control = reinterpret_cast<HWND>(lp);
		if (control == m_format && HIWORD(wp) == CBN_SELCHANGE) {
			change_format();
			return 0;
		}
		if (control == m_browse && HIWORD(wp) == BN_CLICKED) {
			browse();
			return 0;
		}
		switch (LOWORD(wp)) {
		case IDOK:
			if (!m_job)
				start();
			return 0;
		case IDCANCEL:
			// Cancel stops the export, and Close closes the window
			if (m_job)
				m_job->cancel();
			else
				DestroyWindow(hwnd);
			return 0;
		}
		break;
	}

	case DM_GETDEFID:
		// IsDialogMessage asks this when Enter is pressed
		return MAKELRESULT(IDOK, DC_HASDEFID);

	case finished_message:
		finish();
		return 0;

	case WM_TIMER:
		if (wp == progress_timer) {
			update_progress();
			return 0;
		}
		break;

	case WM_CLOSE:
		// The export stops before the window goes
		m_job.reset();
		DestroyWindow(hwnd);
		return 0;

	case WM_DPICHANGED:
		move_to_dpi_rect(hwnd, lp);
		update_fonts();
		layout();
		return 0;

	case WM_NCDESTROY: {
		// Nothing of this object is used after the callback, which may destroy it
		LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
		m_hwnd = nullptr;
		auto closed = std::move(m_cb.closed);
		if (closed)
			closed();
		return result;
	}
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

}
