#include "app/main_window.hpp"

#include "app/about/about_window.hpp"
#include "app/export/export_window.hpp"
#include "app/file_dialog.hpp"
#include "app/icon_pixels.hpp"
#include "app/key_bindings.hpp"
#include "app/main_menu.hpp"
#include "app/media_info/media_info_window.hpp"
#include "app/open_with_prompt.hpp"
#include "app/options/options_window.hpp"
#include "app/speed_steps.hpp"
#include "app/theme/dark_menu_bar.hpp"
#include "app/theme/dark_mode.hpp"
#include "app/volume_steps.hpp"
#include "app/window_proc.hpp"
#include "player/media_describer.hpp"
#include "player/media_info.hpp"
#include "player/player.hpp"
#include "playlist/playlist_file.hpp"
#include "plugins/file_handlers.hpp"
#include "resource.h"
#include "ui_strings.hpp"
#include "update/release_fetch.hpp"
#include "util/file_uri.hpp"
#include "util/text_compare.hpp"
#include "util/utf8.hpp"

#include <commctrl.h>
#include <shellapi.h>

#include <thread>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace tegu {

namespace {

constexpr wchar_t window_class[] = L"tegu_main_window";
constexpr wchar_t video_class[] = L"tegu_video";

constexpr UINT_PTR refresh_timer = 1;
constexpr UINT refresh_interval_ms = 100;
constexpr UINT_PTR hide_timer = 2;
constexpr UINT hide_delay_ms = 2000;

// Initial video area at 96 DPI, above the control bar
constexpr int initial_width = 960;
constexpr int initial_height = 540;

// Percent that Left and Right move the volume by over the volume meter
constexpr int volume_step_fine = 1;

// Hundredths that the wheel and the arrow keys move the speed by over the speed slider
constexpr int speed_step = 5;

// The narrowest the video gets beside the playlist, in pixels at 96 DPI
constexpr int min_video_width = 160;

// For finding a running player and passing it a file to open
constexpr wchar_t instance_mutex_name[] = L"Local\\TeguMediaPlayer.Instance";
constexpr ULONG_PTR open_file_data = 0x54454755; // WM_COPYDATA with a path in UTF-16

// Opens the files other starts of the player handed over
constexpr UINT open_handed_over_message = player::state_message + 1;

// The describer has descriptions of files to take
constexpr UINT descriptions_message = player::state_message + 2;

// The update check has its answer, in a std::optional<release> the message's lParam owns
constexpr UINT update_message = player::state_message + 3;

}

main_window::main_window(HINSTANCE instance) : m_instance(instance), m_settings_file(settings_file::default_path()), m_state_file(app_state_file::default_path()) {
	m_settings = m_settings_file.load();
	m_state = m_state_file.load();
}

main_window::~main_window() {
	if (m_instance_mutex)
		CloseHandle(m_instance_mutex);
}

bool main_window::send_to_running_player(const std::wstring& path) {
	// Every player holds the mutex, so a running one is found whatever its own setting is
	m_instance_mutex = CreateMutexW(nullptr, FALSE, instance_mutex_name);
	if (!m_instance_mutex || GetLastError() != ERROR_ALREADY_EXISTS || !m_settings.single_instance)
		return false;

	// A player started at the same moment may not have its window yet
	HWND running = nullptr;
	for (int tries = 0; !running && tries < 50; tries++) {
		for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, window_class, nullptr));) {
			if (IsWindowVisible(w))
				running = w;
		}
		if (!running)
			Sleep(100);
	}
	if (!running)
		return false;

	COPYDATASTRUCT data = {open_file_data, DWORD(path.size() * sizeof(wchar_t)), const_cast<wchar_t*>(path.data())};
	DWORD_PTR result = 0;
	if (!SendMessageTimeoutW(running, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 5000, &result))
		return false;
	if (IsIconic(running))
		ShowWindowAsync(running, SW_RESTORE);
	SetForegroundWindow(running);
	return true;
}

bool main_window::create(int show_command) {
	WNDCLASSEXW wc = {sizeof(wc)};
	wc.lpfnWndProc = member_window_proc<main_window, &main_window::handle>;
	wc.hInstance = m_instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	wc.hIcon = LoadIconW(m_instance, MAKEINTRESOURCEW(IDI_APP));
	wc.lpszClassName = window_class;
	RegisterClassExW(&wc);

	WNDCLASSEXW vc = {sizeof(vc)};
	vc.style = CS_DBLCLKS;
	vc.lpfnWndProc = member_window_proc<main_window, &main_window::handle_video>;
	vc.hInstance = m_instance;
	vc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	vc.lpszClassName = video_class;
	RegisterClassExW(&vc);

	UINT dpi = GetDpiForSystem();
	RECT rc = {0, 0, MulDiv(initial_width, int(dpi), 96), MulDiv(initial_height + control_bar::default_height, int(dpi), 96)};
	DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
	AdjustWindowRectExForDpi(&rc, style, TRUE, WS_EX_ACCEPTFILES, dpi);
	m_menu = create_main_menu(current_menu_state());
	m_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, window_class, ui_string(str::common::app_name).data(), style, CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, nullptr, m_menu, m_instance, this);
	if (!m_hwnd) {
		DestroyMenu(m_menu);
		return false;
	}

	m_video = CreateWindowExW(0, video_class, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, m_hwnd, nullptr, m_instance, this);
	control_bar::callbacks cb;
	cb.toggle_pause = [this] { run(command::toggle_pause); };
	cb.seek = [this](double seconds, bool done) { m_player->seek(seconds, done ? seek_mode::exact : seek_mode::fast); };
	cb.toggle_mute = [this] { run(command::toggle_mute); };
	cb.volume = [this](float volume) { m_player->set_volume(volume); };
	cb.speed = [this](double speed) { m_player->set_speed(speed); };
	cb.previous_item = [this] { run(command::previous_item); };
	cb.next_item = [this] { run(command::next_item); };
	cb.cycle_repeat = [this] { run(command::cycle_repeat); };
	cb.toggle_shuffle = [this] { run(command::toggle_shuffle); };
	cb.toggle_playlist = [this] { run(command::toggle_playlist); };
	cb.toggle_remaining_time = [this] {
		bool remaining = m_settings.duration == duration_display::remaining;
		m_settings.duration = remaining ? duration_display::total : duration_display::remaining;
		save_settings();
		update_bar();
	};
	cb.toggle_fullscreen = [this] { run(command::toggle_fullscreen); };
	cb.mouse_activity = [this] { show_controls(); };
	if (!m_video || !m_bar.create(m_instance, m_hwnd, std::move(cb)))
		return false;

	// Each change to the playlist shows on the panel, the control bar and the menus
	playlist_panel::callbacks pc;
	pc.play = [this](size_t index) { play_item(index); };
	pc.add = [this](std::vector<std::filesystem::path> paths) { add_to_playlist(paths); };
	pc.remove = [this](std::vector<size_t> indices) {
		m_playlist.remove(indices);
		m_panel.refresh();
		update_bar();
	};
	pc.move = [this](std::vector<size_t> indices, size_t to) {
		size_t first = m_playlist.move(indices, to);
		m_panel.refresh();
		update_bar();
		return first;
	};
	pc.save = [this] { save_playlist(); };
	pc.clear = [this] {
		m_describer->cancel();
		m_playlist.assign({});
		m_panel.refresh();
		update_bar();
	};
	pc.width_changed = [this] { layout(); };
	pc.leave = [this] { SetFocus(m_hwnd); };
	if (!m_panel.create(m_instance, m_hwnd, m_playlist, std::move(pc)))
		return false;
	m_panel.set_shown(m_state.playlist_shown);
	if (m_state.playlist_width > 0)
		m_panel.set_width_96(m_state.playlist_width);
	if (m_state.playlist_columns)
		m_panel.set_columns(*m_state.playlist_columns);
	apply_color_mode();

	m_player = std::make_unique<player>(m_video, m_hwnd);

	// Plugins live in the plugins folder next to the player, which also runs them
	wchar_t executable[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, executable, MAX_PATH);
	std::filesystem::path player_path = executable;
	m_player->set_plugins(find_plugins(player_path.parent_path() / L"plugins"), player_path);
	m_describer = std::make_unique<media_describer>(m_hwnd, descriptions_message, player_path);
	apply_settings();

	// A volume boosted above 100% in the last run starts at 100%, so the next file can't start far
	// louder than expected
	if (m_settings.remember_volume) {
		m_player->set_volume(std::min(m_state.volume, 1.0f));
		m_player->set_muted(m_state.muted);
	}
	set_repeat(m_state.repeat.value_or(m_settings_file.repeated_file() ? repeat_mode::file : repeat_mode::off));
	m_playlist.set_shuffle(m_state.shuffle);
	m_panel.refresh();
	ask_item_details();

	// The app's icon shows where the video would be while nothing plays and for files with only audio
	if (auto icon = static_cast<HICON>(LoadImageW(m_instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 256, 256, LR_DEFAULTCOLOR))) {
		m_player->set_audio_picture(icon_pixels(icon));
		DestroyIcon(icon);
	}
	layout();
	update_title();
	update_bar();

	// The remembered place, unless it is on no monitor now, such as one that was unplugged. A
	// shortcut set to start minimized or maximized still gets its way.
	if (m_settings.remember_window && m_state.window) {
		const window_place& place = *m_state.window;
		RECT normal = {place.left, place.top, place.right, place.bottom};
		if (MonitorFromRect(&normal, MONITOR_DEFAULTTONULL)) {
			WINDOWPLACEMENT wp = {sizeof(wp)};
			wp.rcNormalPosition = normal;
			wp.showCmd = SW_HIDE;
			SetWindowPlacement(m_hwnd, &wp);
			if (place.maximized && (show_command == SW_SHOWNORMAL || show_command == SW_SHOWDEFAULT))
				show_command = SW_SHOWMAXIMIZED;
		}
	}
	ShowWindow(m_hwnd, show_command);
	SetTimer(m_hwnd, refresh_timer, refresh_interval_ms, nullptr);

	// A plugin that tries any file is likely to play the first one, so its process starts now
	std::vector<std::string> fallbacks;
	for (const plugin_description& plugin : enabled_plugins()) {
		if (plugin.fallback)
			fallbacks.push_back(plugin_id(plugin));
	}
	m_player->start_plugins(fallbacks);
	if (m_settings.check_for_updates)
		check_for_updates(false);
	return true;
}

void main_window::open(std::vector<std::filesystem::path> paths) {
	// Paths from the command line may be relative to where the player started
	std::error_code error;
	for (std::filesystem::path& path : paths) {
		if (!has_uri_scheme(path.wstring()))
			path = std::filesystem::absolute(path, error);
	}
	std::vector<playlist_item> items = items_from(paths);
	if (items.empty()) {
		std::wstring text = format_ui_string(str::main_window::nothing_to_play, paths.empty() ? std::wstring() : paths[0].filename().wstring());
		MessageBoxW(m_hwnd, text.c_str(), ui_string(str::common::app_name).data(), MB_OK | MB_ICONINFORMATION);
		return;
	}
	size_t first = 0;
	if (m_settings.opening == open_action::add) {
		first = m_playlist.size();
		m_playlist.insert(first, std::move(items));
	} else {
		if (!ask_to_save_playlist(str::main_window::save_before_replacing))
			return;

		// A playlist file opened by itself is the playlist as that file saved it
		bool whole_file = paths.size() == 1 && find_playlist_format(paths[0]);
		m_describer->cancel();
		m_playlist.assign(std::move(items));
		if (whole_file)
			m_playlist.mark_saved();
	}
	m_panel.refresh();
	play_item(first);
	ask_item_details();
	update_bar();
}

extension_filter main_window::media_filter() const {
	std::vector<std::string> plugin_extensions;
	for (const plugin_description& plugin : enabled_plugins())
		plugin_extensions.insert(plugin_extensions.end(), plugin.extensions.begin(), plugin.extensions.end());
	return [plugin_extensions = std::move(plugin_extensions)](std::string_view extension) {
		return std::find(plugin_extensions.begin(), plugin_extensions.end(), extension) != plugin_extensions.end();
	};
}

std::vector<playlist_item> main_window::items_from(const std::vector<std::filesystem::path>& paths) const {
	extension_filter wanted = media_filter();
	std::vector<playlist_item> items;
	for (const std::filesystem::path& path : paths) {
		std::error_code error;
		if (std::filesystem::is_directory(path, error)) {
			for (const std::filesystem::path& file : files_in_folder(path, wanted, true))
				items.push_back({file.wstring()});
			continue;
		}
		std::optional<std::vector<playlist_item>> listed = find_playlist_format(path) ? read_playlist(path) : std::nullopt;
		if (listed) {
			for (playlist_item& item : *listed)
				item.playlist = path.wstring();
			items.insert(items.end(), std::make_move_iterator(listed->begin()), std::make_move_iterator(listed->end()));
		} else
			items.push_back({path.wstring()});
	}
	return items;
}

void main_window::add_to_playlist(const std::vector<std::filesystem::path>& paths) {
	std::vector<playlist_item> items = items_from(paths);
	if (items.empty())
		return;
	size_t first = m_playlist.size();
	m_playlist.insert(first, std::move(items));
	m_panel.refresh();
	if (!m_player->has_media())
		play_item(first);
	ask_item_details();
	update_bar();
}

std::wstring main_window::current_playlist_file() const {
	std::optional<size_t> current = m_playlist.current();
	return current ? m_playlist[*current].playlist : std::wstring();
}

bool main_window::play_item(size_t index) {
	if (index >= m_playlist.size())
		return false;
	std::wstring location = m_playlist[index].location;
	std::optional<std::string> handler = choose_handler(location);
	if (!handler)
		return false;
	remember_position();
	m_playlist.set_current(index);
	int start = m_settings.resume ? resume_position(m_state, location) : 0;
	m_player->open(location, start, *handler, 0, current_playlist_file());
	m_panel.refresh();
	update_title();
	update_bar();
	return true;
}

// A file of sub-tracks keeps the length the playlist gave, since each sub-track has its own
void main_window::take_up_item_details() {
	std::shared_ptr<const media_info> info = m_player->info();
	if (!info)
		return;
	double length = m_player->duration();
	std::optional<double> duration;
	if (std::isfinite(length) && length > 0 && m_player->sub_track_count() <= 1)
		duration = length;
	if (m_playlist.take_details(m_player->path(), tagged_title(*info), duration))
		m_panel.refresh();
}

// Streams aren't described, since reading them can take long
void main_window::ask_item_details() {
	for (size_t index : m_playlist.ask_details()) {
		const std::wstring& location = m_playlist[index].location;
		if (!has_uri_scheme(location))
			m_describer->request(location);
	}
}

void main_window::take_descriptions() {
	bool changed = false;
	for (const media_describer::description& d : m_describer->take()) {
		if (!d.info)
			continue;
		std::optional<double> duration;
		if (std::isfinite(d.duration) && d.duration > 0 && d.info->sub_tracks.size() <= 1)
			duration = d.duration;
		changed = m_playlist.take_details(d.path, tagged_title(*d.info), duration) || changed;
	}
	if (changed)
		m_panel.refresh();
}

repeat_mode main_window::repeat() const {
	return m_player->repeat() ? repeat_mode::file : m_playlist.repeat() ? repeat_mode::playlist : repeat_mode::off;
}

void main_window::set_repeat(repeat_mode mode) {
	m_player->set_repeat(mode == repeat_mode::file);
	m_playlist.set_repeat(mode == repeat_mode::playlist);
}

bool main_window::save_playlist() {
	if (m_playlist.empty())
		return false;
	std::vector<save_type> types;
	for (const playlist_format* format : playlist_formats())
		types.push_back({std::wstring(ui_string(format->name)), from_utf8(format->extension)});
	std::optional<std::wstring> path = pick_save_file(m_hwnd, types);
	if (!path)
		return false;
	if (write_playlist(*path, m_playlist.items())) {
		m_playlist.mark_saved();
		return true;
	}
	std::wstring text = format_ui_string(str::main_window::cant_save_playlist, *path);
	MessageBoxW(m_hwnd, text.c_str(), ui_string(str::common::app_name).data(), MB_OK | MB_ICONWARNING);
	return false;
}

// A playlist of one file is no loss, so only a longer one asks
bool main_window::ask_to_save_playlist(string_id question) {
	if (m_playlist.saved() || m_playlist.size() < 2)
		return true;
	enum : int { save_button = 100, discard_button };
	const TASKDIALOG_BUTTON buttons[] = {
		{save_button, ui_string(str::main_window::save_button).data()},
		{discard_button, ui_string(str::main_window::discard_button).data()},
	};
	TASKDIALOGCONFIG dialog = {sizeof(dialog)};
	dialog.hwndParent = m_hwnd;
	dialog.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
	dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
	dialog.pszWindowTitle = ui_string(str::common::app_name).data();
	dialog.pszMainInstruction = ui_string(question).data();
	dialog.cButtons = UINT(std::size(buttons));
	dialog.pButtons = buttons;
	dialog.nDefaultButton = save_button;
	int answer = IDCANCEL;
	if (FAILED(TaskDialogIndirect(&dialog, &answer, nullptr, nullptr)))
		return false;
	if (answer == discard_button)
		return true;
	return answer == save_button && save_playlist();
}

std::vector<plugin_description> main_window::enabled_plugins() const {
	std::vector<plugin_description> plugins = m_player->usable_plugins();
	std::erase_if(plugins, [&](const plugin_description& p) {
		return std::find(m_settings.disabled_plugins.begin(), m_settings.disabled_plugins.end(), plugin_id(p)) != m_settings.disabled_plugins.end();
	});
	return plugins;
}

std::optional<std::string> main_window::choose_handler(const std::wstring& path) {
	std::vector<plugin_description> plugins = enabled_plugins();
	std::vector<std::string> claiming = claiming_handlers(plugins, path, read_file_header(path));
	std::string settled = settled_handler(claiming, m_settings.file_handlers, path);
	if (!settled.empty() || claiming.empty())
		return settled; // with no handler, the player says that no plugin plays the file

	std::vector<open_with_prompt::handler> choices;
	for (const std::string& id : claiming)
		choices.push_back({id, from_utf8(handler_name(id, plugins))});
	std::wstring file_name = std::filesystem::path(path).filename().wstring();
	std::optional<open_with_prompt::answer> answer = ask_open_with(m_instance, m_hwnd, file_name, std::move(choices), m_colors.dark);
	if (!answer)
		return std::nullopt;

	// Always replaces what files with this extension opened with before. The list stays in the
	// extensions' order, as the settings file keeps it.
	if (answer->always) {
		std::string extension = file_extension(path);
		std::vector<remembered_handler>& remembered = m_settings.file_handlers;
		std::erase_if(remembered, [&](const remembered_handler& r) { return r.extension == extension; });
		auto at = std::find_if(remembered.begin(), remembered.end(), [&](const remembered_handler& r) { return r.extension > extension; });
		remembered.insert(at, {extension, answer->handler});
		m_describer->set_file_handlers(remembered);
		save_settings();
	}
	return answer->handler;
}

bool main_window::open_sub_track(int index) {
	std::wstring path = m_player->path();
	if (path.empty() || index < 0 || index >= m_player->sub_track_count())
		return false;
	m_player->open(path, 0, m_player->handler(), index, current_playlist_file());
	update_title();
	update_bar();
	return true;
}

// A file opens on its first sub-track, so where a later one stopped isn't kept
void main_window::remember_position() {
	std::wstring path = m_player->path();
	if (m_settings.resume && !path.empty() && m_player->sub_track() == 0)
		tegu::remember_position(m_state, path, m_player->position(), m_player->duration());
}

void main_window::apply_settings() {
	m_player->set_plugin_settings(m_settings.plugin_settings);
	apply_visualizer();
	m_describer->set_plugins(enabled_plugins());
	m_describer->set_plugin_settings(m_settings.plugin_settings);
	m_describer->set_file_handlers(m_settings.file_handlers);
	m_player->set_limiter(m_settings.limiter);
	m_player->set_conversion(m_settings.conversion);
	m_player->set_replay_gain(m_settings.replay_gain);
	m_player->set_audio_device(m_settings.audio_device);
	m_player->set_audio_buffer(m_settings.audio_buffer / 1000.0);
	m_player->set_stream_buffer(m_settings.stream_buffer / 1000.0);
	m_player->set_output_mode(m_settings.exclusive_mode ? output_mode::exclusive : m_settings.spatial_sound ? output_mode::spatial : output_mode::shared);
	m_player->set_audio_delay(m_settings.audio_delay / 1000.0);
	m_player->set_audio_languages(m_settings.audio_languages);
	m_player->set_video_options(m_settings.video);

	// The options window applies each change at once, so only a change of the mode themes the
	// windows again
	if (wants_dark() != m_colors.dark)
		apply_color_mode();
}

bool main_window::wants_dark() const {
	switch (m_settings.theme) {
	case color_mode::light:
		return false;
	case color_mode::dark:
		return true;
	default:
		return system_uses_dark_mode();
	}
}

menu_state main_window::current_menu_state() const {
	menu_state st;
	st.has_media = m_player && m_player->has_media();
	st.has_audio = m_player && m_player->has_audio() && !m_player->export_formats().empty();
	st.muted = m_player && m_player->muted();
	st.repeat = m_player ? repeat() : repeat_mode::off;
	st.shuffle = m_playlist.shuffle();
	st.fullscreen = m_fullscreen;
	st.playlist_shown = m_panel.shown();
	st.has_items = !m_playlist.empty();
	st.has_next_item = m_playlist.next().has_value();
	st.has_previous_item = m_playlist.previous().has_value();
	st.seek_step = m_settings.seek_step;
	st.seek_step_long = m_settings.seek_step_long;
	if (m_player) {
		std::vector<plugin_description> plugins = enabled_plugins();
		std::string playing = m_player->handler();
		std::vector<std::string> ids = open_with_handlers();
		for (size_t i = 0; i < ids.size(); i++) {
			st.handlers.push_back(from_utf8(handler_name(ids[i], plugins)));
			if (ids[i] == playing)
				st.current_handler = int(i);
		}

		std::shared_ptr<const media_info> info = m_player->info();
		if (info && info->sub_tracks.size() > 1) {
			for (const info_field& sub_track : info->sub_tracks)
				st.sub_tracks.push_back(sub_track.name);
			st.current_sub_track = m_player->sub_track();
		}

		std::vector<std::string> visualizers = visualizer_ids();
		for (size_t i = 0; i < visualizers.size(); i++) {
			st.visualizers.push_back(from_utf8(handler_name(visualizers[i], plugins)));
			if (visualizers[i] == m_player->visualizer())
				st.current_visualizer = int(i);
		}
	}
	return st;
}

std::vector<std::string> main_window::open_with_handlers() const {
	std::vector<std::string> ids;
	for (const plugin_description& plugin : enabled_plugins()) {
		if (plugin.has_role(msg::plays_files))
			ids.push_back(plugin_id(plugin));
	}
	return ids;
}

std::vector<std::string> main_window::visualizer_ids() const {
	std::vector<std::string> ids;
	for (const plugin_description& plugin : enabled_plugins()) {
		if (plugin.has_role(msg::visualizer))
			ids.push_back(plugin_id(plugin));
	}
	return ids;
}

void main_window::apply_visualizer() {
	std::vector<std::string> ids = visualizer_ids();
	bool enabled = std::find(ids.begin(), ids.end(), m_state.visualizer) != ids.end();
	m_player->set_visualizer(enabled ? m_state.visualizer : std::string());
}

void main_window::apply_color_mode() {
	bool dark = wants_dark();
	m_colors = make_palette(dark);
	set_dark_title_bar(m_hwnd, dark);
	set_menu_color_mode(dark);
	m_bar.set_dark(dark);
	DrawMenuBar(m_hwnd);
	RedrawWindow(m_hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
	if (m_options)
		m_options->apply_theme(dark);
	if (m_about)
		m_about->apply_theme(dark);
	if (m_media_info)
		m_media_info->apply_theme(dark);
	if (m_export)
		m_export->apply_theme(dark);
	m_panel.apply_theme(dark);
}

LRESULT main_window::handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	if (LRESULT drawn; handle_dark_menu_bar(hwnd, msg, wp, lp, m_colors, drawn))
		return drawn;
	if (is_color_change(msg, lp))
		apply_color_mode();

	switch (msg) {
	case WM_SIZE:
		layout();
		// Pausing for a minimize resumes when the window comes back, unless the user paused or played
		// since
		if (wp == SIZE_MINIMIZED && m_settings.pause_minimized && m_player && m_player->has_media() && !m_player->paused()) {
			m_player->set_paused(true);
			m_paused_by_minimize = true;
		} else if (wp != SIZE_MINIMIZED && m_paused_by_minimize) {
			m_paused_by_minimize = false;
			if (m_player->paused())
				m_player->set_paused(false);
		}
		return 0;

	case WM_MOVE:
	case WM_DISPLAYCHANGE:
		// The video may now be on another monitor, or its monitor may have turned HDR on or off
		if (m_player)
			m_player->video_window_changed();
		return 0;

	case WM_GETMINMAXINFO: {
		auto* info = reinterpret_cast<MINMAXINFO*>(lp);
		info->ptMinTrackSize = {dpi_scale(hwnd, 320), dpi_scale(hwnd, 200)};
		return 0;
	}

	case WM_DPICHANGED: {
		move_to_dpi_rect(m_hwnd, lp);
		m_bar.dpi_changed();
		m_panel.dpi_changed();
		layout();
		return 0;
	}

	case WM_KEYDOWN:
		if (key_down(wp))
			return 0;
		break;

	case WM_COMMAND:
		// Menu items, which come without a control
		if (lp == 0 && HIWORD(wp) == 0) {
			if (std::optional<command> c = command_for_menu_id(LOWORD(wp))) {
				run(*c);
				return 0;
			}
			// Open with plays the file again from where it is, without remembering the choice. The same
			// handler keeps the sub-track.
			if (std::optional<size_t> index = open_with_index(LOWORD(wp))) {
				std::vector<std::string> ids = open_with_handlers();
				std::wstring path = m_player->path();
				double position = m_player->position();
				if (*index < ids.size() && !path.empty()) {
					int sub_track = ids[*index] == m_player->handler() ? m_player->sub_track() : 0;
					m_player->open(path, std::isnan(position) ? 0.0 : position, ids[*index], sub_track, current_playlist_file());
				}
				update_title();
				update_bar();
				return 0;
			}
			if (std::optional<size_t> index = sub_track_index(LOWORD(wp))) {
				open_sub_track(int(*index));
				return 0;
			}
			if (std::optional<int> index = visualizer_index(LOWORD(wp))) {
				std::vector<std::string> ids = visualizer_ids();
				if (*index < int(ids.size())) {
					m_state.visualizer = *index < 0 ? std::string() : ids[size_t(*index)];
					apply_visualizer();
				}
				return 0;
			}
		}
		break;

	case WM_INITMENUPOPUP:
		update_main_menu(m_menu, current_menu_state());
		return 0;

	case WM_COPYDATA: {
		// Another start of the player hands over its file. It opens after this returns, since asking
		// which handler should open it would keep the other start waiting.
		auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lp);
		if (data->dwData != open_file_data)
			break;
		std::wstring path(static_cast<const wchar_t*>(data->lpData), data->cbData / sizeof(wchar_t));
		if (!path.empty()) {
			m_handed_over.push_back(std::move(path));
			PostMessageW(hwnd, open_handed_over_message, 0, 0);
		}
		return TRUE;
	}

	case update_message:
		take_update_answer(lp);
		return 0;

	case open_handed_over_message:
		// Files handed over together, such as several opened at once from File Explorer, make one
		// playlist
		if (!m_handed_over.empty())
			open(std::exchange(m_handed_over, {}));
		return 0;

	case WM_SYSKEYDOWN:
		if (wp == VK_RETURN) {
			run(command::toggle_fullscreen);
			return 0;
		}
		break;

	case WM_SYSCHAR:
		// Alt+Enter is handled on key down, and its character would beep
		if (wp == L'\r')
			return 0;
		break;

	case WM_MOUSEWHEEL: {
		// Wheels with finer steps than a notch add up to one before anything moves
		m_wheel_delta += GET_WHEEL_DELTA_WPARAM(wp);
		int notches = m_wheel_delta / WHEEL_DELTA;
		m_wheel_delta -= notches * WHEEL_DELTA;
		if (notches == 0)
			return 0;

		using area = control_bar::area;
		area at = wheel_area(m_bar.pointer_area(), m_settings.wheel);
		if (at == area::seek)
			seek_by(m_settings.seek_step, notches);
		else if (at == area::speed)
			change_speed(notches);
		else if (at == area::volume)
			change_volume(m_settings.volume_step, notches);
		return 0;
	}

	case WM_DROPFILES: {
		auto drop = reinterpret_cast<HDROP>(wp);
		std::vector<std::filesystem::path> paths;
		UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
		for (UINT i = 0; i < count; i++) {
			std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
			DragQueryFileW(drop, i, path.data(), UINT(path.size() + 1));
			if (!path.empty())
				paths.emplace_back(std::move(path));
		}
		DragFinish(drop);
		if (!paths.empty()) {
			open(std::move(paths));
			SetForegroundWindow(m_hwnd);
		}
		return 0;
	}

	case descriptions_message:
		take_descriptions();
		return 0;

	case WM_TIMER:
		if (wp == refresh_timer) {
			update_bar();
			m_player->stop_idle_plugins();
		} else if (wp == hide_timer) {
			hide_controls();
		}
		return 0;

	case player::state_message:
		// At the end of a sub-track, the next one plays. Repeat plays the same one again instead,
		// and the file never ends.
		if (m_player->ended() && open_sub_track(m_player->sub_track() + 1))
			return 0;
		// Then the next item of the playlist plays. A file that can't play gives way to the next
		// one, but not around to the first again, so a playlist of such files stops.
		if (m_player->ended() || (m_player->failed() && !m_playlist.at_last())) {
			if (std::optional<size_t> next = m_playlist.next(); next && play_item(*next))
				return 0;
		}
		take_up_item_details();
		update_title();
		update_bar();
		// A file opened or closed, or another audio track plays
		if (m_media_info)
			m_media_info->refresh();
		return 0;

	case WM_ENDSESSION:
		// Windows ends the process after this when the user signs out or shuts down, without
		// WM_DESTROY
		if (wp)
			save_state();
		return 0;

	case WM_CLOSE:
		if (!ask_to_save_playlist(str::main_window::save_before_closing))
			return 0;
		break;

	case WM_DESTROY:
		KillTimer(m_hwnd, refresh_timer);
		KillTimer(m_hwnd, hide_timer);
		save_state();
		m_describer.reset();
		m_player.reset();
		// Fullscreen took the menu bar off the window, which no longer destroys it
		if (m_fullscreen)
			DestroyMenu(m_menu);
		m_menu = nullptr;
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT main_window::handle_video(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	switch (msg) {
	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
		ValidateRect(hwnd, nullptr);
		if (m_player)
			m_player->video_window_changed();
		return 0;

	case WM_SIZE:
		if (m_player)
			m_player->video_window_changed();
		return 0;

	case WM_LBUTTONDOWN:
		// The keyboard comes back to the player's keys from the playlist
		SetFocus(m_hwnd);
		break;

	case WM_LBUTTONDBLCLK:
		run(command::toggle_fullscreen);
		return 0;

	case WM_MOUSEMOVE: {
		// Windows also sends this when the cursor is shown or hidden, so only real moves count
		POINT pt;
		GetCursorPos(&pt);
		if (pt.x == m_last_cursor.x && pt.y == m_last_cursor.y)
			break;
		m_last_cursor = pt;
		show_controls();
		return 0;
	}

	case WM_SETCURSOR:
		if (m_controls_hidden && LOWORD(lp) == HTCLIENT) {
			SetCursor(nullptr);
			return TRUE;
		}
		break;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

bool main_window::key_down(WPARAM key) {
	std::optional<command> c = command_for_key(key, GetKeyState(VK_CONTROL) < 0, m_bar.pointer_area());
	return c && run(*c);
}

bool main_window::run(command c) {
	bool media = m_player->has_media();
	switch (c) {
	case command::open:
		if (std::vector<std::wstring> paths = pick_media_files(m_hwnd); !paths.empty())
			open(std::vector<std::filesystem::path>(paths.begin(), paths.end()));
		break;
	case command::add_to_playlist:
		if (std::vector<std::wstring> paths = pick_media_files(m_hwnd); !paths.empty())
			add_to_playlist(std::vector<std::filesystem::path>(paths.begin(), paths.end()));
		break;
	case command::save_playlist:
		if (m_playlist.empty())
			return false;
		save_playlist();
		break;
	case command::export_audio:
		if (!m_player->has_audio())
			return false;
		show_export();
		break;
	case command::exit:
		SendMessageW(m_hwnd, WM_CLOSE, 0, 0);
		return true;
	case command::toggle_pause:
		// Without a file, play starts the playlist where it was
		if (!media) {
			std::optional<size_t> item = m_playlist.current() ? m_playlist.current() : m_playlist.next();
			if (!item)
				return false;
			play_item(*item);
			break;
		}
		m_paused_by_minimize = false;
		m_player->toggle_pause();
		break;
	case command::next_item:
	case command::previous_item: {
		std::optional<size_t> item = c == command::next_item ? m_playlist.next() : m_playlist.previous();
		if (!item)
			return false;
		play_item(*item);
		break;
	}
	case command::seek_back:
	case command::seek_forward:
	case command::seek_back_long:
	case command::seek_forward_long: {
		int step = c == command::seek_back_long || c == command::seek_forward_long ? m_settings.seek_step_long : m_settings.seek_step;
		bool back = c == command::seek_back || c == command::seek_back_long;
		if (!seek_by(step, back ? -1 : 1))
			return false;
		break;
	}
	case command::go_to_start:
		if (!media)
			return false;
		m_player->seek(0, seek_mode::exact);
		break;
	case command::step_frame:
		if (!media)
			return false;
		m_player->step_frame();
		break;
	case command::step_back_frame:
		if (!media)
			return false;
		m_player->step_back_frame();
		break;
	case command::volume_up:
		change_volume(m_settings.volume_step, 1);
		break;
	case command::volume_down:
		change_volume(m_settings.volume_step, -1);
		break;
	case command::volume_up_fine:
		change_volume(volume_step_fine, 1);
		break;
	case command::volume_down_fine:
		change_volume(volume_step_fine, -1);
		break;
	case command::toggle_mute:
		m_player->set_muted(!m_player->muted());
		break;
	case command::speed_up:
		change_speed(1);
		break;
	case command::speed_down:
		change_speed(-1);
		break;
	case command::cycle_repeat: {
		repeat_mode mode = repeat();
		set_repeat(mode == repeat_mode::off ? repeat_mode::playlist : mode == repeat_mode::playlist ? repeat_mode::file : repeat_mode::off);
		break;
	}
	case command::repeat_off:
		set_repeat(repeat_mode::off);
		break;
	case command::repeat_playlist:
		set_repeat(repeat_mode::playlist);
		break;
	case command::repeat_file:
		set_repeat(repeat_mode::file);
		break;
	case command::toggle_shuffle:
		m_playlist.set_shuffle(!m_playlist.shuffle());
		break;
	case command::next_sub_track:
		if (!media || !open_sub_track(m_player->sub_track() + 1))
			return false;
		break;
	case command::previous_sub_track:
		if (!media || !open_sub_track(m_player->sub_track() - 1))
			return false;
		break;
	case command::next_audio_track:
		if (!media)
			return false;
		m_player->cycle_audio_track();
		break;
	case command::toggle_fullscreen:
		set_fullscreen(!m_fullscreen);
		break;
	case command::leave_fullscreen:
		if (!m_fullscreen)
			return false;
		set_fullscreen(false);
		break;
	case command::toggle_playlist:
		m_panel.set_shown(!m_panel.shown());
		layout();
		break;
	case command::media_info:
		show_media_info(info_tab_id::general);
		break;
	case command::codec_info:
		show_media_info(info_tab_id::codec);
		break;
	case command::options:
		show_options();
		break;
	case command::check_for_updates:
		check_for_updates(true);
		break;
	case command::about:
		show_about();
		break;
	}
	update_bar();
	return true;
}

void main_window::show_options() {
	if (m_options) {
		m_options->show();
		return;
	}
	auto window = std::make_unique<options_window>();
	options_window::callbacks cb;
	cb.change = [this](const settings& values) {
		m_settings = values;
		apply_settings();
		update_bar();
	};
	cb.save = [this, change = cb.change](const settings& values) {
		change(values);
		save_settings();
	};
	cb.closed = [this] { m_options.reset(); };
	if (!window->create(m_instance, m_hwnd, m_settings, m_player->plugins(), std::move(cb)))
		return;
	window->apply_theme(m_colors.dark);
	m_options = std::move(window);
	m_options->show();
}

void main_window::show_media_info(info_tab_id tab) {
	if (m_media_info) {
		m_media_info->show(tab);
		return;
	}
	auto window = std::make_unique<media_info_window>();
	auto source = [this] { return media_snapshot{m_player->info(), m_player->statistics()}; };
	if (!window->create(m_instance, m_hwnd, source, [this] { m_media_info.reset(); }))
		return;
	window->apply_theme(m_colors.dark);
	m_media_info = std::move(window);
	m_media_info->show(tab);
}

void main_window::show_export() {
	if (m_export) {
		m_export->show();
		return;
	}
	export_window::input input;
	input.source = m_player->export_source();
	input.source_path = m_player->path();
	input.source_format = m_player->export_source_format();
	input.formats = m_player->export_formats();
	input.choices = m_state.last_export;
	if (!input.source || input.formats.empty())
		return;
	export_window::callbacks callbacks;
	callbacks.remember = [this](const export_choices& choices) { m_state.last_export = choices; };

	// The mix of playback, without its balance and mono, which are for listening
	callbacks.mix = [this] {
		mix_options mix;
		mix.levels = m_settings.conversion.levels;
		mix.prevent_clipping = m_settings.conversion.prevent_clipping;
		mix.upmix = m_settings.conversion.upmix;
		return mix;
	};
	callbacks.closed = [this] { m_export.reset(); };
	auto window = std::make_unique<export_window>();
	if (!window->create(m_instance, m_hwnd, std::move(input), std::move(callbacks)))
		return;
	window->apply_theme(m_colors.dark);
	m_export = std::move(window);
	m_export->show();
}

void main_window::show_about() {
	if (m_about) {
		m_about->show();
		return;
	}
	auto window = std::make_unique<about_window>();
	if (!window->create(m_instance, m_hwnd, [this] { m_about.reset(); }))
		return;
	window->apply_theme(m_colors.dark);
	m_about = std::move(window);
	m_about->show();
}

void main_window::check_for_updates(bool announce) {
	m_update_announce = m_update_announce || announce;
	if (m_update_check_running)
		return;
	m_update_check_running = true;
	// The thread outlives the window when the player exits before GitHub answers, and then has no one
	// to tell
	std::thread([hwnd = m_hwnd] {
		auto* answer = new std::optional<release>(fetch_latest_release());
		if (!PostMessageW(hwnd, update_message, 0, reinterpret_cast<LPARAM>(answer)))
			delete answer;
	}).detach();
}

void main_window::take_update_answer(LPARAM answer) {
	std::unique_ptr<std::optional<release>> latest(reinterpret_cast<std::optional<release>*>(answer));
	bool announce = std::exchange(m_update_announce, false);
	m_update_check_running = false;
	const wchar_t* title = ui_string(str::common::app_name).data();
	version current = current_version();
	if (*latest && (*latest)->number > current) {
		std::wstring text = format_ui_string(str::update_check::newer_release, version_text((*latest)->number), version_text(current));
		if (MessageBoxW(m_hwnd, text.c_str(), title, MB_YESNO | MB_ICONINFORMATION) == IDYES)
			ShellExecuteW(m_hwnd, L"open", from_utf8((*latest)->url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	} else if (announce) {
		std::wstring text = *latest ? format_ui_string(str::update_check::up_to_date, version_text(current)) : std::wstring(ui_string(str::update_check::failed));
		MessageBoxW(m_hwnd, text.c_str(), title, MB_OK | (*latest ? MB_ICONINFORMATION : MB_ICONWARNING));
	}
}

void main_window::save_settings() {
	if (m_settings_file.path().empty() || m_settings_file.save(m_settings))
		return;
	std::wstring text = format_ui_string(str::main_window::cant_save_options, m_settings_file.path().wstring());
	MessageBoxW(m_hwnd, text.c_str(), ui_string(str::common::app_name).data(), MB_OK | MB_ICONWARNING);
}

// Saved as the window closes, where a failure can only be ignored, since a message would hold up
// the exit
void main_window::save_state() {
	if (!m_player)
		return;
	m_state.volume = m_player->volume();
	m_state.muted = m_player->muted();
	remember_position();
	m_state.repeat = repeat();
	m_state.shuffle = m_playlist.shuffle();
	m_state.playlist_shown = m_panel.shown();
	m_state.playlist_width = m_panel.width_96();
	m_state.playlist_columns = m_panel.columns();

	// Fullscreen keeps the windowed place to go back to
	WINDOWPLACEMENT wp = m_windowed_placement;
	if (!m_fullscreen)
		GetWindowPlacement(m_hwnd, &wp);
	const RECT& r = wp.rcNormalPosition;
	bool maximized = wp.showCmd == SW_SHOWMAXIMIZED || (wp.showCmd == SW_SHOWMINIMIZED && (wp.flags & WPF_RESTORETOMAXIMIZED));
	m_state.window = window_place{r.left, r.top, r.right, r.bottom, maximized};
	m_state_file.save(m_state);
}

bool main_window::route_dialog_message(MSG& msg) {
	return (m_options && IsDialogMessageW(m_options->hwnd(), &msg)) || (m_about && IsDialogMessageW(m_about->hwnd(), &msg)) ||
		(m_media_info && IsDialogMessageW(m_media_info->hwnd(), &msg)) || (m_export && IsDialogMessageW(m_export->hwnd(), &msg));
}

void main_window::layout() {
	if (!m_video || !m_bar.hwnd())
		return;
	RECT rc;
	GetClientRect(m_hwnd, &rc);
	int bar_height = m_bar.height();
	int above_bar = std::max(0, int(rc.bottom) - bar_height);

	// The playlist stands right of the video above the bar, leaving the video some room
	int panel_width = std::max(0, std::min(m_panel.width(), int(rc.right) - dpi_scale(m_hwnd, min_video_width)));
	bool panel_visible = m_panel.shown() && panel_width > 0 && !(m_fullscreen && m_controls_hidden);
	UINT panel_show = panel_visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
	if (!panel_visible && m_panel.contains(GetFocus()))
		SetFocus(m_hwnd);

	if (m_fullscreen) {
		// The bar and the playlist float over the video and hide when the mouse rests
		UINT bar_show = m_controls_hidden ? SWP_HIDEWINDOW : SWP_SHOWWINDOW;
		SetWindowPos(m_video, nullptr, 0, 0, rc.right, rc.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
		SetWindowPos(m_bar.hwnd(), HWND_TOP, 0, above_bar, rc.right, bar_height, SWP_NOACTIVATE | bar_show);
		SetWindowPos(m_panel.hwnd(), HWND_TOP, rc.right - panel_width, 0, panel_width, above_bar, SWP_NOACTIVATE | panel_show);
	} else {
		int video_width = rc.right - (panel_visible ? panel_width : 0);
		SetWindowPos(m_video, nullptr, 0, 0, video_width, above_bar, SWP_NOZORDER | SWP_NOACTIVATE);
		SetWindowPos(m_panel.hwnd(), nullptr, video_width, 0, panel_width, above_bar, SWP_NOZORDER | SWP_NOACTIVATE | panel_show);
		SetWindowPos(m_bar.hwnd(), nullptr, 0, above_bar, rc.right, bar_height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}
}

void main_window::set_fullscreen(bool fullscreen) {
	if (fullscreen == m_fullscreen)
		return;
	m_fullscreen = fullscreen;

	LONG style = GetWindowLongW(m_hwnd, GWL_STYLE);
	SetMenu(m_hwnd, fullscreen ? nullptr : m_menu);
	if (fullscreen) {
		GetWindowPlacement(m_hwnd, &m_windowed_placement);
		MONITORINFO monitor = {sizeof(monitor)};
		GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
		const RECT& r = monitor.rcMonitor;
		SetWindowLongW(m_hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
		SetWindowPos(m_hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
		show_controls();
	} else {
		KillTimer(m_hwnd, hide_timer);
		m_controls_hidden = false;
		SetWindowLongW(m_hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
		SetWindowPlacement(m_hwnd, &m_windowed_placement);
		SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
	}
	layout();
	update_bar();
}

void main_window::show_controls() {
	if (!m_fullscreen)
		return;
	if (m_controls_hidden) {
		m_controls_hidden = false;
		layout();
	}
	SetTimer(m_hwnd, hide_timer, hide_delay_ms, nullptr);
}

void main_window::hide_controls() {
	if (!m_fullscreen || m_bar.dragging())
		return;

	// Keep the bar and the playlist while the mouse is on them
	POINT pt;
	GetCursorPos(&pt);
	HWND under = WindowFromPoint(pt);
	if (under == m_bar.hwnd() || m_panel.contains(under))
		return;

	KillTimer(m_hwnd, hide_timer);
	m_controls_hidden = true;
	layout();
	if (WindowFromPoint(pt) == m_video)
		SetCursor(nullptr);
}

void main_window::update_title() {
	std::wstring title = m_player->title();
	std::wstring_view app_name = ui_string(str::common::app_name);
	SetWindowTextW(m_hwnd, title.empty() ? app_name.data() : format_ui_string(str::main_window::title, title, app_name).c_str());
}

void main_window::update_bar() {
	if (!m_player)
		return;
	control_bar::state st;
	st.has_media = m_player->has_media();
	st.paused = !st.has_media || m_player->paused();
	st.position = m_player->position();
	st.duration = m_player->duration();
	st.volume = m_player->volume();
	st.speed = m_player->speed();
	st.muted = m_player->muted();
	st.repeat = repeat();
	st.shuffle = m_playlist.shuffle();
	st.playlist_shown = m_panel.shown();
	st.has_items = !m_playlist.empty();
	st.has_previous = m_playlist.previous().has_value();
	st.has_next = m_playlist.next().has_value();
	st.fullscreen = m_fullscreen;
	st.remaining_time = m_settings.duration == duration_display::remaining;
	m_bar.set_state(st);
}

void main_window::change_volume(int step_percent, int steps) {
	m_player->set_volume(step_volume(m_player->volume(), step_percent, steps));
	update_bar();
}

void main_window::change_speed(int steps) {
	m_player->set_speed(step_speed(m_player->speed(), speed_step, steps));
	update_bar();
}

bool main_window::seek_by(int step_seconds, int steps) {
	double position = m_player->position();
	if (!m_player->has_media() || std::isnan(position))
		return false;
	m_player->seek(position + double(step_seconds) * steps, seek_mode::exact);
	return true;
}

}
