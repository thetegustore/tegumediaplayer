#include "player/player.hpp"

#include "audio/wasapi_output.hpp"
#include "player/session.hpp"
#include "player/unplayable_source.hpp"
#include "plugins/plugin_source.hpp"
#include "ui_strings.hpp"

#include <tegu/layouts.h>

#include <algorithm>

namespace tegu {

namespace {

// A change of speed seeks to the position when the video lags the clock it follows by more than
// this many seconds of media
constexpr double catch_up_lag = 1.0;

}

player::player(HWND video_window, HWND notify_window, std::unique_ptr<audio_output> audio)
	: m_video_window(video_window), m_notify_window(notify_window), m_audio(audio ? std::move(audio) : std::make_unique<wasapi_output>()) {
	// A name of its own for each player, since a process may have more than one
	static std::atomic<int> players = 0;
	m_tap_name = L"Local\\TeguMediaPlayer.Audio." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(players++);
	m_tap = audio_tap::create(m_tap_name);
	m_presenter_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	m_presenter = std::thread([this] { present_main(); });
}

player::~player() {
	close();
	m_quit = true;
	SetEvent(m_presenter_wake);
	m_presenter.join();
	CloseHandle(m_presenter_wake);
	std::lock_guard lock(m_visualizer_mutex);
	m_visualizer.reset();
}

void player::open(const std::wstring& path, double start, const std::string& handler, int sub_track, const std::wstring& playlist) {
	close();
	std::vector<std::string> languages;
	{
		std::lock_guard lock(m_options_mutex);
		languages = m_audio_languages;
	}
	auto s = std::make_shared<session>(path, start, std::move(languages), [this] { wake_presenter(); });
	s->sub_track = std::max(sub_track, 0);
	s->playlist = playlist;
	s->source = make_source(*s, handler);
	{
		// Under the lock set_speed takes, so a change of speed reaches either this session or the last
		std::lock_guard lock(m_session_mutex);
		s->set_speed(m_speed);
		m_session = s;
	}
	s->read_thread = std::thread([p = s.get()] { p->source->run(); });
	wake_presenter();
	notify();
}

std::unique_ptr<media_source> player::make_source(session& s, const std::string& handler) {
	std::vector<plugin_description> usable = usable_plugins();
	auto plugin = std::find_if(usable.begin(), usable.end(), [&](const plugin_description& p) { return plugin_id(p) == handler; });
	if (plugin == usable.end()) {
		s.handler.clear();
		s.sub_track = 0;
		return std::make_unique<unplayable_source>(s, static_cast<source_host&>(*this), std::wstring(ui_string(str::player::no_plugin)));
	}
	s.handler = handler;
	return std::make_unique<plugin_source>(s, static_cast<source_host&>(*this), process_for(*plugin), plugin->name);
}

plugin_process& player::process_for(const plugin_description& plugin) {
	std::unique_ptr<plugin_process>& process = m_plugin_processes[plugin.path].process;
	if (!process) {
		process = std::make_unique<plugin_process>(m_plugin_host, plugin.path, m_plugin_timeouts);
		process->set_settings(setting_values(plugin.settings.settings, m_plugin_settings[plugin_id(plugin)]));
	}
	return *process;
}

void player::start_plugins(const std::vector<std::string>& ids) {
	for (const plugin_description& plugin : usable_plugins()) {
		if (std::find(ids.begin(), ids.end(), plugin_id(plugin)) != ids.end())
			process_for(plugin).start();
	}
}

void player::set_plugins(std::vector<plugin_description> plugins, std::filesystem::path host_executable, plugin_timeouts timeouts) {
	m_plugins = std::move(plugins);
	m_plugin_host = std::move(host_executable);
	m_plugin_timeouts = timeouts;
}

void player::set_plugin_settings(const std::map<std::string, plugin_setting_values>& values) {
	for (const plugin_description& plugin : m_plugins) {
		std::string id = plugin_id(plugin);
		auto given = values.find(id);
		plugin_setting_values plugin_values = given == values.end() ? plugin_setting_values() : given->second;
		if (plugin_values == m_plugin_settings[id])
			continue;
		m_plugin_settings[id] = plugin_values;
		auto slot = m_plugin_processes.find(plugin.path);
		if (slot != m_plugin_processes.end())
			slot->second.process->set_settings(setting_values(plugin.settings.settings, plugin_values));
		if (std::shared_ptr<plugin_visualizer> v = current_visualizer(); v && v->plugin() == plugin.path)
			v->set_settings(setting_values(plugin.settings.settings, plugin_values));
	}
}

void player::set_visualizer(const std::string& id) {
	if (id == visualizer())
		return;
	auto plugin = std::find_if(m_plugins.begin(), m_plugins.end(), [&](const plugin_description& p) { return p.has_role(msg::visualizer) && plugin_id(p) == id; });
	std::shared_ptr<plugin_visualizer> v;
	if (plugin != m_plugins.end()) {
		v = std::make_shared<plugin_visualizer>(m_plugin_host, plugin->path, plugin->name, m_plugin_timeouts, m_tap_name);
		v->set_settings(setting_values(plugin->settings.settings, m_plugin_settings[id]));
	}

	// The presenter thread may hold the last one until it looks again
	{
		std::lock_guard lock(m_visualizer_mutex);
		m_visualizer = std::move(v);
		m_visualizer_id = id;
	}
	wake_presenter();
}

std::string player::visualizer() const {
	std::lock_guard lock(m_visualizer_mutex);
	return m_visualizer_id;
}

std::wstring player::visualizer_error() const {
	std::shared_ptr<plugin_visualizer> v = current_visualizer();
	return v && v->failed() ? v->error() : std::wstring();
}

std::shared_ptr<plugin_visualizer> player::current_visualizer() const {
	std::lock_guard lock(m_visualizer_mutex);
	return m_visualizer;
}

std::vector<plugin_description> player::usable_plugins() const {
	std::vector<plugin_description> usable;
	for (const plugin_description& plugin : m_plugins) {
		auto it = m_plugin_processes.find(plugin.path);
		if (it == m_plugin_processes.end() || !it->second.process->unusable())
			usable.push_back(plugin);
	}
	return usable;
}

// The open file's source has stopped by the time another opens, so only its plugin's process is in
// use
void player::stop_idle_plugins() {
	std::shared_ptr<session> s = current();
	std::string playing = s ? s->handler : std::string();
	auto now = std::chrono::steady_clock::now();
	for (const plugin_description& plugin : m_plugins) {
		auto it = m_plugin_processes.find(plugin.path);
		if (it == m_plugin_processes.end())
			continue;
		plugin_slot& slot = it->second;
		if (plugin_id(plugin) == playing || !slot.process->running()) {
			slot.idle_since.reset();
			continue;
		}
		if (!slot.idle_since)
			slot.idle_since = now;
		else if (now - *slot.idle_since >= std::chrono::milliseconds(m_plugin_timeouts.idle_ms)) {
			slot.process->stop();
			slot.idle_since.reset();
		}
	}
}

std::string player::handler() const {
	auto s = current();
	return s ? s->handler : std::string();
}

int player::sub_track() const {
	auto s = current();
	return s ? s->sub_track : 0;
}

int player::sub_track_count() const {
	auto s = current();
	return s && s->opened ? s->sub_track_count : 0;
}

void player::close() {
	std::shared_ptr<session> s;
	{
		std::lock_guard lock(m_session_mutex);
		s = std::move(m_session);
	}
	if (!s)
		return;

	// The source stops its own threads before the read thread returns
	s->abort = true;
	s->source->abort();
	s->video_frames.abort();
	s->audio_frames.abort();
	{
		std::lock_guard lock(s->request_mutex);
		s->request_cv.notify_all();
	}
	{
		std::lock_guard lock(m_device_mutex);
		m_device_cv.notify_all();
	}
	s->read_thread.join();

	// The source starts the audio output on the session when a track opens, so the output lets go of
	// the session once the read thread has stopped
	m_audio->set_source(nullptr);
	m_audio->set_paused(false);

	wake_presenter();
	notify();
}

bool player::has_media() const {
	auto s = current();
	return s && s->opened;
}

bool player::paused() const {
	auto s = current();
	return s && s->paused;
}

bool player::ended() const {
	auto s = current();
	return s && s->ended;
}

bool player::failed() const {
	auto s = current();
	if (!s)
		return false;
	std::lock_guard lock(s->info_mutex);
	return !s->error.empty();
}

void player::set_paused(bool paused) {
	auto s = current();
	if (!s || !s->opened)
		return;

	// Playing after the end starts over
	if (!paused && s->ended)
		seek(0, seek_mode::exact);

	// Stepped frames left the audio behind, so audio restarts at the shown frame
	if (!paused && s->stepped.exchange(false)) {
		double shown = s->video_clock.get();
		if (!std::isnan(shown) && !s->ended)
			seek(s->media_time(shown - s->start_time), seek_mode::exact);
	}

	apply_pause(*s, paused);
}

void player::apply_pause(session& s, bool paused) {
	if (s.paused.exchange(paused) == paused)
		return;
	s.video_clock.set_paused(paused);
	s.audio_clock.set_paused(paused);
	s.external_clock.set_paused(paused);
	m_audio->set_paused(paused);
	wake_presenter();
	notify();
}

void player::toggle_pause() {
	set_paused(!paused());
}

double player::position() const {
	auto s = current();
	if (!s || !s->opened)
		return NAN;
	{
		std::lock_guard lock(s->request_mutex);
		if (s->seek_pending || s->seek_running)
			return s->seek_target;
	}
	double duration = s->duration;
	if (s->ended && !std::isnan(duration))
		return duration;

	double t = s->position_time();
	if (std::isnan(t))
		t = s->video_clock.shown();
	if (std::isnan(t))
		return s->last_seek_target;
	t = s->media_time(t - s->start_time);
	if (!std::isnan(duration))
		t = std::min(t, duration);
	return std::max(t, 0.0);
}

double player::duration() const {
	auto s = current();
	return s && s->opened ? s->duration.load() : NAN;
}

void player::seek(double seconds, seek_mode mode) {
	auto s = current();
	if (s && s->opened)
		request_seek(*s, seconds, mode);
}

void player::request_seek(session& s, double seconds, seek_mode mode) {
	if (double duration = s.duration; !std::isnan(duration))
		seconds = std::min(seconds, duration);
	seconds = std::max(seconds, 0.0);
	{
		std::lock_guard lock(s.request_mutex);
		s.seek_pending = true;
		s.seek_target = seconds;
		s.seek_kind = mode;
	}
	s.request_cv.notify_all();
}

void player::step_frame() {
	auto s = current();
	if (!s || !s->opened || !s->has_video)
		return;
	apply_pause(*s, true);
	s->step = true;
	s->stepped = true;
	wake_presenter();
}

void player::step_back_frame() {
	auto s = current();
	if (!s || !s->opened || !s->has_video)
		return;
	double shown = s->media_time(s->shown_time);
	if (std::isnan(shown))
		return;
	apply_pause(*s, true);

	// The decoder shows the frame covering an exact seek's target, with 1 ms of tolerance. Aiming
	// at the middle of the previous frame keeps rounding from landing on a neighbor.
	double duration = std::max(s->shown_duration.load(), 0.004);
	double target;
	{
		std::lock_guard lock(s->request_mutex);
		// A step still on its way already aims at a frame middle, so this one goes a frame further
		// back from there
		if (s->seek_pending || s->seek_running)
			target = s->seek_target - duration;
		else
			target = shown - duration / 2;
	}
	request_seek(*s, target, seek_mode::exact);
}

double player::frame_time() const {
	auto s = current();
	return s ? s->media_time(s->shown_time) : NAN;
}

bool player::save_frame(const std::wstring& path) {
	return save_image(path, false);
}

bool player::save_view(const std::wstring& path) {
	return save_image(path, true);
}

void player::set_audio_picture(pixel_image picture) {
	if (picture.empty() || picture.pixels.size() != size_t(picture.width) * size_t(picture.height))
		return;
	auto p = std::make_unique<pixel_image>(std::move(picture));
	{
		std::lock_guard lock(m_picture_mutex);
		m_new_picture = std::move(p);
	}
	wake_presenter();
}

bool player::save_image(const std::wstring& path, bool view) {
	auto request = std::make_unique<frame_request>();
	request->path = path;
	request->view = view;
	std::future<bool> done = request->done.get_future();
	{
		std::lock_guard lock(m_frame_request_mutex);
		if (m_frame_request)
			return false;
		m_frame_request = std::move(request);
	}
	wake_presenter();
	return done.get();
}

void player::cycle_audio_track() {
	auto s = current();
	if (!s || !s->opened || s->audio_track_count < 2)
		return;
	{
		std::lock_guard lock(s->request_mutex);
		s->audio_switch_pending = true;
	}
	s->request_cv.notify_all();
}

void player::set_volume(float volume) {
	m_volume = volume > 0 ? volume : 0.0f;
}

void player::set_muted(bool muted) {
	m_muted = muted;
}

void player::set_speed(double speed) {
	if (!std::isfinite(speed) || speed <= 0)
		return;
	std::shared_ptr<session> s;
	{
		std::lock_guard lock(m_session_mutex);
		m_speed = speed;
		s = m_session;
		if (s)
			s->set_speed(speed);
	}

	// Video that fell behind at a speed its decoder couldn't keep up with would otherwise decode
	// every frame it missed. A seek to the position drops them, and the video resumes in step.
	if (s && s->opened && s->master_time() - s->video_clock.get() > catch_up_lag)
		request_seek(*s, position(), seek_mode::exact);
	wake_presenter();
}

void player::set_conversion(const audio_conversion& conversion) {
	// The set loads before anything plays through it
	if (conversion.headphone_virtualization)
		m_hrtf.request(conversion.hrtf_path);
	m_audio_conversion = std::make_shared<const audio_conversion>(conversion);
}

void player::set_audio_device(const std::wstring& id) {
	m_audio->set_device(id);
}

void player::set_audio_buffer(double seconds) {
	m_audio->set_buffer_length(seconds);
}

void player::set_output_mode(output_mode mode) {
	m_audio->set_mode(mode);
}

void player::set_audio_delay(double seconds) {
	if (std::isfinite(seconds) && seconds >= 0)
		m_audio_delay = seconds;
}

void player::set_stream_buffer(double seconds) {
	if (std::isfinite(seconds) && seconds >= 0)
		m_stream_buffer = seconds;
}

double player::audio_frame_seconds() const {
	return std::max(audio_queue_requests * m_audio->largest_request(), m_stream_buffer.load()) * m_speed / audio_queue_frames;
}

void player::set_audio_languages(std::vector<std::string> languages) {
	std::lock_guard lock(m_options_mutex);
	m_audio_languages = std::move(languages);
}


void player::set_video_options(const video_options& options) {
	{
		std::lock_guard lock(m_options_mutex);
		m_video_options = options;
	}
	m_video_options_changed = true;
	wake_presenter();
}

std::wstring player::path() const {
	auto s = current();
	return s ? s->path : std::wstring();
}

void player::set_repeat(bool repeat) {
	m_repeat = repeat;
	std::shared_ptr<session> s = current();
	if (!s)
		return;

	// With repeat off, the media ends where the pass that plays ends. The source may have read and
	// decoded passes after it, which the frame queues and the sources drop from there on.
	if (repeat) {
		s->end_bound = NAN;
		return;
	}
	double now = s->master_time();
	s->end_media_at(s->pass_end(std::isnan(now) ? s->start_time : now));
	wake_presenter();
}

std::wstring player::title() const {
	auto s = current();
	if (!s)
		return {};
	size_t slash = s->path.find_last_of(L"\\/");
	std::wstring name = slash == std::wstring::npos ? s->path : s->path.substr(slash + 1);

	// An error names the file, and an error after the file opened stopped it while it played
	std::lock_guard lock(s->info_mutex);
	if (!s->error.empty())
		return format_ui_string(s->opened ? str::player::stopped_playing : str::player::cant_open, name, s->error);
	if (!s->opened)
		return name;

	// The media's own names, from its tags and its sub-tracks, where it has them
	std::shared_ptr<const media_info> info = s->info.load();
	std::wstring title = tagged_title(*info);
	if (!title.empty())
		name = std::move(title);
	if (s->sub_track_count > 1 && size_t(s->sub_track) < info->sub_tracks.size())
		name = format_ui_string(str::player::sub_track_title, name, info->sub_tracks[size_t(s->sub_track)].name);
	return name + s->audio_label;
}

std::shared_ptr<const media_info> player::info() const {
	auto s = current();
	return s && s->opened ? s->info.load() : nullptr;
}

playback_statistics player::statistics() const {
	playback_statistics st;
	auto s = current();
	if (!s || !s->opened)
		return st;

	st.video_stream = s->video_stream;
	st.audio_stream = s->audio_stream;
	st.gpu_decoding = s->stats.gpu_decoding;
	st.video_format = s->stats.video_format_name();
	if (st.audio_stream >= 0) {
		st.output = m_audio->playing_format();
		st.output_detail = m_audio->playing_detail();
	}

	st.bytes_read = s->stats.bytes_read;
	st.read_rate = s->stats.read_rate;
	st.video_decoded = s->stats.video_decoded + s->stats.video_skipped_by_source;
	st.video_shown = s->stats.video_shown;
	st.video_skipped = s->stats.video_skipped + s->stats.video_skipped_by_source;
	st.audio_decoded = s->stats.audio_decoded;
	st.audio_gaps = s->stats.audio_gaps;
	return st;
}

void player::video_window_changed() {
	m_window_changed = true;
	wake_presenter();
}

std::shared_ptr<session> player::current() const {
	std::lock_guard lock(m_session_mutex);
	return m_session;
}

void player::notify() {
	PostMessageW(m_notify_window, state_message, 0, 0);
}

void player::wake_presenter() {
	SetEvent(m_presenter_wake);
}

void player::audio_started(session& s) {
	int channels = s.audio_ambisonic.active() ? s.audio_ambisonic.total_channels() : int(s.audio_speakers.size());
	m_audio->set_source_format({s.audio_sample_rate, channels, layouts::channel_mask(s.audio_speakers)});
	m_audio->set_source([this, &s](float* out, uint32_t frames, const audio_output::format& fmt, double delay) {
		fill_audio(s, out, frames, fmt, delay);
	});
}

void player::flush_audio_output() {
	m_audio->flush();
}

ID3D11Device* player::wait_for_device(const session& s) {
	std::unique_lock lock(m_device_mutex);
	m_device_cv.wait(lock, [&] { return m_device_ready || s.abort; });
	return m_device;
}

}
