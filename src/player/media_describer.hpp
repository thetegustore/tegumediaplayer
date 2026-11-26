#pragma once

#include "player/media_info.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_process.hpp"
#include "plugins/plugin_settings.hpp"

#include <cmath>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

namespace tegu {

// Reads what files hold, such as their tags and length, without playing them. It works on a thread
// of its own, one file at a time in the order asked, and posts a message to a window when
// descriptions are ready. A file opens with the handler that would play it without asking the
// user: the only one that claims it, or the one remembered for its extension. Other files aren't
// described.
//
// A plugin describes files in a process of its own, apart from the one that plays them. The
// process starts when one of the plugin's files waits to be described, and ends once no file waited
// for the idle time of the timeouts.
class media_describer {
public:
	struct description {
		std::wstring path;
		std::shared_ptr<const media_info> info; // null when the file can't be read
		double duration = NAN;                  // seconds
	};

	// Plugins run in the host executable, with plugin_host_argument
	media_describer(HWND notify_window, UINT message, std::filesystem::path host_executable, plugin_timeouts timeouts = {});
	~media_describer();

	media_describer(const media_describer&) = delete;
	media_describer& operator=(const media_describer&) = delete;

	// The plugins files can open with
	void set_plugins(std::vector<plugin_description> plugins);

	// The values the user set for each plugin, by plugin ID
	void set_plugin_settings(std::map<std::string, plugin_setting_values> values);

	// What files with each extension always open with
	void set_file_handlers(std::vector<remembered_handler> remembered);

	// Describes the file after the ones asked for before
	void request(std::wstring path);

	// Forgets the files that wait to be described
	void cancel();

	// The descriptions done since the last call, in the order they were done
	std::vector<description> take();

private:
	void run();
	description describe(const std::wstring& path);
	description describe_with_ffmpeg(const std::wstring& path);
	description describe_with_plugin(const std::wstring& path, const plugin_description& plugin, const plugin_setting_values& values);

	HWND m_notify;
	UINT m_message;
	std::filesystem::path m_host_executable;
	plugin_timeouts m_timeouts;
	HANDLE m_wake = nullptr; // set when the describer is destroyed, which stops waits for plugins

	// Shared with the thread
	std::mutex m_mutex;
	std::condition_variable m_changed;
	bool m_stop = false;
	std::deque<std::wstring> m_waiting;
	std::vector<description> m_done;
	std::vector<plugin_description> m_plugins;
	std::map<std::string, plugin_setting_values> m_plugin_settings;
	std::vector<remembered_handler> m_remembered;

	// The thread's own
	std::map<std::filesystem::path, std::unique_ptr<plugin_process>> m_processes;

	std::thread m_thread; // last, so it starts after the rest is ready
};

}
