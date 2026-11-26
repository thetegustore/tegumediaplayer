#pragma once

#include "plugins/plugin_protocol.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include <windows.h>

namespace tegu {

// How long the player waits for a plugin process before it takes the plugin as hung
struct plugin_timeouts {
	DWORD open_ms = 15000;     // for a file to open
	DWORD heartbeat_ms = 5000; // between heartbeats while a file plays
	DWORD quit_ms = 2000;      // for the process to end when asked
	DWORD idle_ms = 5000;      // that a process with no file to play or describe keeps running
};

// The process a plugin runs in. The player starts it from the executable with plugin_host_argument
// and keeps it for the files the plugin plays. A job ends the process when the player ends, however
// the player ends.
//
// One thread at a time starts the process and waits for replies. Any thread may send commands and
// set the settings.
class plugin_process {
public:
	struct reply {
		plugin_reply type;
		std::vector<uint8_t> payload;
	};

	plugin_process(std::filesystem::path host_executable, std::filesystem::path plugin, plugin_timeouts timeouts);
	~plugin_process();

	plugin_process(const plugin_process&) = delete;
	plugin_process& operator=(const plugin_process&) = delete;

	const std::filesystem::path& plugin() const { return m_plugin; }
	const plugin_timeouts& timeouts() const { return m_timeouts; }

	// Starts the process unless it runs. Returns false when it can't start.
	bool start();

	bool running() const;
	DWORD process_id() const { return m_process_id; }
	HANDLE process() const { return m_process; }

	bool send(plugin_command command, const void* payload = nullptr, uint32_t size = 0);

	// The value of each of the plugin's settings in order, which the process gets as it starts and at
	// once while it runs
	void set_settings(std::vector<std::string> values);

	// The next reply other than a heartbeat. Returns nothing when the wake event is set, the process
	// ends or the time runs out.
	std::optional<reply> wait_reply(HANDLE wake, DWORD timeout_ms);

	// Whether no heartbeat came for longer than the heartbeat timeout
	bool missed_heartbeats() const;

	// Ends the process now, such as when it stopped responding or a file must stop at once.
	void kill();

	// Asks the process to end, and ends it when it doesn't within the quit timeout. start() starts it
	// again, and the failures stay counted.
	void stop();

	// Times the process crashed or hung. After a few, the player doesn't use the plugin again until
	// it starts again.
	// The player reads the count on the UI thread, and a file's source counts on its read thread.
	int failures() const { return m_failures; }
	void count_failure() { m_failures++; }
	bool unusable() const { return m_failures >= max_failures; }

private:
	// The crashes and hangs after which the player doesn't use the plugin again
	static constexpr int max_failures = 3;

	void read_main();
	void close_handles();

	std::filesystem::path m_host_executable;
	std::filesystem::path m_plugin;
	plugin_timeouts m_timeouts;
	std::atomic<int> m_failures = 0;

	HANDLE m_job = nullptr;
	HANDLE m_process = nullptr;
	DWORD m_process_id = 0;

	// One message at a time goes down the pipe
	std::mutex m_send_mutex;
	HANDLE m_to_process = nullptr;
	std::vector<std::string> m_settings;
	HANDLE m_from_process = nullptr;
	std::thread m_reader;

	// Filled by the reader thread
	std::mutex m_mutex;
	std::deque<reply> m_replies;
	HANDLE m_reply_event = nullptr; // set while replies wait
	std::atomic<double> m_last_heartbeat = 0;
};

}
