#pragma once

#include "export/audio_export.hpp"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace tegu {

// An export running on a thread of its own, which opens the source, encodes it and reports how it
// ended
class export_job {
public:
	// Opens the audio with the factory on the job's thread, which waits for a plugin to start where
	// the audio comes from one, and exports it. The callback runs on the job's thread once the export
	// ends, such as to post a message to a window.
	using source_factory = std::function<std::unique_ptr<pcm_source>(std::string& error)>;
	export_job(source_factory factory, const export_settings& settings, std::filesystem::path path, std::function<void()> finished);

	// Cancels the export if it still runs, and waits for the thread
	~export_job();

	export_job(const export_job&) = delete;
	export_job& operator=(const export_job&) = delete;

	// The share of the audio that is done, from 0 to 1, or NAN while its length is unknown
	double fraction() const { return m_progress.fraction; }

	void cancel() { m_progress.cancel = true; }

	// Whether the export ended, which makes result() ready
	bool finished() const { return m_finished; }

	// How it ended. Only a finished job has one.
	export_result result() const;

private:
	void run(source_factory factory, export_settings settings, std::filesystem::path path);

	export_progress m_progress;
	std::atomic<bool> m_finished = false;
	mutable std::mutex m_mutex;
	export_result m_result;
	std::function<void()> m_callback;
	std::thread m_thread;
};

}
