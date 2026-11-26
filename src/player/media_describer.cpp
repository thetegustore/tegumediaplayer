#include "player/media_describer.hpp"

#include "ffmpeg/ffmpeg.hpp"
#include "player/ffmpeg_source/describe_media.hpp"
#include "plugins/plugin_media_info.hpp"
#include "util/utf8.hpp"

#include <objbase.h>

#include <algorithm>
#include <cstring>

namespace tegu {

namespace {

// FFmpeg stops waiting on a file when the describer is destroyed
int interrupt_callback(void* opaque) {
	return WaitForSingleObject(static_cast<HANDLE>(opaque), 0) == WAIT_OBJECT_0 ? 1 : 0;
}

}

media_describer::media_describer(HWND notify_window, UINT message, std::filesystem::path host_executable, plugin_timeouts timeouts)
	: m_notify(notify_window), m_message(message), m_host_executable(std::move(host_executable)), m_timeouts(timeouts) {
	m_wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_thread = std::thread([this] { run(); });
}

media_describer::~media_describer() {
	{
		std::lock_guard lock(m_mutex);
		m_stop = true;
	}
	SetEvent(m_wake);
	m_changed.notify_all();
	m_thread.join();
	CloseHandle(m_wake);
}

void media_describer::set_plugins(std::vector<plugin_description> plugins) {
	std::lock_guard lock(m_mutex);
	m_plugins = std::move(plugins);
}

void media_describer::set_plugin_settings(std::map<std::string, plugin_setting_values> values) {
	std::lock_guard lock(m_mutex);
	m_plugin_settings = std::move(values);
}

void media_describer::set_file_handlers(std::vector<remembered_handler> remembered) {
	std::lock_guard lock(m_mutex);
	m_remembered = std::move(remembered);
}

void media_describer::request(std::wstring path) {
	{
		std::lock_guard lock(m_mutex);
		m_waiting.push_back(std::move(path));
	}
	m_changed.notify_all();
}

void media_describer::cancel() {
	std::lock_guard lock(m_mutex);
	m_waiting.clear();
}

std::vector<media_describer::description> media_describer::take() {
	std::lock_guard lock(m_mutex);
	return std::exchange(m_done, {});
}

void media_describer::run() {
	// Cover art from plugins is decoded with the Windows Imaging Component, a COM API
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	for (;;) {
		std::wstring path;
		{
			std::unique_lock lock(m_mutex);
			// Plugin processes end once nothing waited for the idle time
			auto work = [&] { return m_stop || !m_waiting.empty(); };
			if (!m_changed.wait_for(lock, std::chrono::milliseconds(m_timeouts.idle_ms), work)) {
				lock.unlock();
				m_processes.clear();
				lock.lock();
				m_changed.wait(lock, work);
			}
			if (m_stop)
				break;
			path = std::move(m_waiting.front());
			m_waiting.pop_front();
		}

		description d = describe(path);
		bool first = false;
		{
			std::lock_guard lock(m_mutex);
			first = m_done.empty();
			m_done.push_back(std::move(d));
		}
		if (first)
			PostMessageW(m_notify, m_message, 0, 0);
	}
	m_processes.clear();
	if (SUCCEEDED(com))
		CoUninitialize();
}

media_describer::description media_describer::describe(const std::wstring& path) {
	std::vector<plugin_description> plugins;
	std::vector<remembered_handler> remembered;
	plugin_setting_values values;
	{
		std::lock_guard lock(m_mutex);
		plugins = m_plugins;
		remembered = m_remembered;
	}
	std::string handler = settled_handler(claiming_handlers(plugins, path, read_file_header(path)), remembered, path);
	if (handler == ffmpeg_id)
		return describe_with_ffmpeg(path);
	auto plugin = std::find_if(plugins.begin(), plugins.end(), [&](const plugin_description& p) { return plugin_id(p) == handler; });
	if (handler.empty() || plugin == plugins.end())
		return {path};
	{
		std::lock_guard lock(m_mutex);
		values = m_plugin_settings[handler];
	}
	return describe_with_plugin(path, *plugin, values);
}

media_describer::description media_describer::describe_with_ffmpeg(const std::wstring& path) {
	AVFormatContext* ic = avformat_alloc_context();
	ic->interrupt_callback.callback = interrupt_callback;
	ic->interrupt_callback.opaque = m_wake;
	if (avformat_open_input(&ic, to_utf8(path).c_str(), nullptr, nullptr) < 0)
		return {path};
	av::format_context_ptr format(ic);
	if (avformat_find_stream_info(ic, nullptr) < 0)
		return {path};
	description d = {path, std::make_shared<const media_info>(describe_media(ic))};
	if (ic->duration != AV_NOPTS_VALUE)
		d.duration = double(ic->duration) / AV_TIME_BASE;
	return d;
}

media_describer::description media_describer::describe_with_plugin(const std::wstring& path, const plugin_description& plugin, const plugin_setting_values& values) {
	std::unique_ptr<plugin_process>& process = m_processes[plugin.path];
	if (!process)
		process = std::make_unique<plugin_process>(m_host_executable, plugin.path, m_timeouts);
	process->set_settings(setting_values(plugin.settings.settings, values));
	if (!process->start()) {
		m_processes.erase(plugin.path);
		return {path};
	}

	// Without an adapter, the plugin draws no video on the GPU
	open_payload open = {LUID{}, 0, 0};
	std::string utf8 = to_utf8(path);
	std::vector<uint8_t> payload(sizeof(open));
	std::memcpy(payload.data(), &open, sizeof(open));
	payload.insert(payload.end(), utf8.begin(), utf8.end());
	process->send(plugin_command::open, payload.data(), uint32_t(payload.size()));
	plugin_file_messages messages;
	std::optional<plugin_process::reply> reply = wait_for_open(*process, m_wake, messages);

	// A process that crashed, hung or answered what the player doesn't understand starts again for the
	// next file
	if (!reply || reply->type != plugin_reply::opened || !messages.has_media()) {
		if (!reply || reply->type != plugin_reply::failed) {
			process->kill();
			m_processes.erase(plugin.path);
		}
		return {path};
	}
	description d = {path, std::make_shared<const media_info>(messages.info(path, plugin.name, 0))};
	if (messages.media().duration >= 0)
		d.duration = messages.media().duration;
	process->send(plugin_command::close);
	return d;
}

}
