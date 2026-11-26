#include "app/export/export_window.hpp"

#include "app/file_dialog.hpp"
#include "app/owned_window.hpp"
#include "app/ui_font.hpp"
#include "app/window_proc.hpp"
#include "app/window_text.hpp"
#include "export/export_format.hpp"
#include "ui_strings.hpp"
#include "util/text_compare.hpp"
#include "util/utf8.hpp"

#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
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

std::wstring quality_label(const quality_choice& quality) {
	switch (quality.kind) {
	case quality_kind::bit_depth:
		return quality.value == 32 ? std::wstring(ui_string(s::float_depth)) : format_ui_string(s::bit_depth, quality.value);
	case quality_kind::bit_rate:
		return format_ui_string(s::bit_rate, quality.value);
	case quality_kind::quality:
		return format_ui_string(s::quality_level, quality.value);
	case quality_kind::lame_vbr:
		return format_ui_string(s::lame_vbr, quality.value);
	}
	return {};
}

// The path with the extension the format uses, where it ends in the extension of a format
std::wstring with_format_extension(const std::wstring& text, const export_format& format) {
	std::filesystem::path path(text);
	std::wstring extension = path.extension().wstring();
	if (extension.size() < 2)
		return text;
	for (const export_format* known : export_formats()) {
		if (equal_ignoring_case(extension, L"." + std::wstring(known->info().extension))) {
			path.replace_extension(L"." + std::wstring(format.info().extension));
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
	for (const export_format* format : export_formats())
		format_names.push_back(std::wstring(ui_string(format->info().name)));
	m_format = m_rows.add_choice(ui_string(s::format).data(), format_names);
	m_file = m_rows.add_path(ui_string(s::file).data(), m_browse);
	m_quality = m_rows.add_choice(ui_string(s::quality).data(), {}, ui_string(s::quality_help).data());
	m_rate = m_rows.add_choice(ui_string(s::sample_rate).data(), {}, ui_string(s::sample_rate_help).data());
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
	std::span<const export_format* const> formats = export_formats();
	for (size_t i = 0; i < formats.size(); i++) {
		if (formats[i]->info().id == last.format)
			format_index = i;
	}
	select(m_format, int(format_index));
	fill_format_lists(last);

	// Beside the file the audio comes from, unless the last export went to a folder
	std::filesystem::path source(m_input.source_path);
	std::filesystem::path folder = last.folder.empty() ? source.parent_path() : std::filesystem::path(last.folder);
	std::wstring name = source.stem().wstring() + L"." + std::wstring(current_format().info().extension);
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
	std::span<const export_format* const> formats = export_formats();
	int index = selected(m_format);
	return *formats[size_t(std::clamp(index, 0, int(formats.size()) - 1))];
}

void export_window::fill_format_lists(const export_choices& choices) {
	const export_format& format = current_format();
	const export_format_info& info = format.info();
	m_listed_format = std::string(info.id);

	SendMessageW(m_quality, CB_RESETCONTENT, 0, 0);
	for (const quality_choice& quality : info.qualities)
		SendMessageW(m_quality, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(quality_label(quality).c_str()));
	auto remembered = choices.qualities.find(std::string(info.id));
	size_t quality = remembered != choices.qualities.end() && size_t(remembered->second) < info.qualities.size() ? size_t(remembered->second) : info.default_quality;
	select(m_quality, int(quality));

	SendMessageW(m_rate, CB_RESETCONTENT, 0, 0);
	m_rates = {0};
	for (int rate : export_sample_rates(format))
		m_rates.push_back(rate);
	for (int rate : m_rates) {
		std::wstring text = rate == 0 ? std::wstring(ui_string(s::same_as_source)) : format_ui_string(s::hertz, rate);
		SendMessageW(m_rate, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
	}
	auto rate = std::find(m_rates.begin(), m_rates.end(), choices.sample_rate);
	select(m_rate, rate == m_rates.end() ? 0 : int(rate - m_rates.begin()));

	// Mono and stereo, where the format takes both
	SendMessageW(m_channels, CB_RESETCONTENT, 0, 0);
	m_channel_counts = {0, 1};
	if (export_max_channels(format) >= 2)
		m_channel_counts.push_back(2);
	for (int count : m_channel_counts) {
		std::wstring text(ui_string(count == 0 ? s::same_as_source : count == 1 ? s::mono : s::stereo));
		SendMessageW(m_channels, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
	}
	auto channels = std::find(m_channel_counts.begin(), m_channel_counts.end(), choices.channels);
	select(m_channels, channels == m_channel_counts.end() ? 0 : int(channels - m_channel_counts.begin()));
}

export_choices export_window::shown_choices() const {
	export_choices choices = m_input.choices;
	const export_format_info& info = current_format().info();
	choices.format = std::string(info.id);
	choices.qualities[choices.format] = std::max(selected(m_quality), 0);
	choices.sample_rate = m_rates[size_t(std::clamp(selected(m_rate), 0, int(m_rates.size()) - 1))];
	choices.channels = m_channel_counts[size_t(std::clamp(selected(m_channels), 0, int(m_channel_counts.size()) - 1))];
	return choices;
}

// Another format keeps the choices of the format shown before it, as far as they fit, and changes
// the extension of the file
void export_window::change_format() {
	// The lists still belong to the format before
	export_choices& choices = m_input.choices;
	choices.qualities[m_listed_format] = std::max(selected(m_quality), 0);
	choices.sample_rate = m_rates[size_t(std::clamp(selected(m_rate), 0, int(m_rates.size()) - 1))];
	choices.channels = m_channel_counts[size_t(std::clamp(selected(m_channels), 0, int(m_channel_counts.size()) - 1))];
	fill_format_lists(choices);
	update_window_text(m_file, with_format_extension(window_text(m_file), current_format()));
}

void export_window::browse() {
	const export_format_info& info = current_format().info();
	std::vector<save_type> types = {{std::wstring(ui_string(info.name)), std::wstring(info.extension)}};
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
	std::filesystem::path path(text);
	if (!path.has_extension())
		path += L"." + std::wstring(format.info().extension);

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
	settings.format = &format;
	settings.quality = size_t(std::max(selected(m_quality), 0));
	settings.sample_rate = choices.sample_rate;
	settings.channels = choices.channels;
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
