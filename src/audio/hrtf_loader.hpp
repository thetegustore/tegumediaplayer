#pragma once

#include "audio/hrtf.hpp"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace tegu {

// Loads HRTF sets on a thread of its own, so playback never waits for one. A set stays until the
// set of a later request has loaded. A file that doesn't load gives the bundled set.
class hrtf_loader {
public:
	hrtf_loader() = default;
	~hrtf_loader();

	hrtf_loader(const hrtf_loader&) = delete;
	hrtf_loader& operator=(const hrtf_loader&) = delete;

	// Asks for the set of the SOFA file, or the bundled set for an empty path, and returns at once.
	// Asking for the path of the last request again does nothing.
	void request(const std::wstring& path);

	// The set that loaded last, or null before the first has loaded
	std::shared_ptr<const hrtf_set> current() const;

private:
	void run();

	mutable std::mutex m_mutex;
	std::condition_variable m_wake;
	std::optional<std::wstring> m_requested; // the path of the last request
	std::optional<std::wstring> m_waiting;   // a request the thread hasn't started on
	std::shared_ptr<const hrtf_set> m_current;
	bool m_quit = false;
	std::thread m_thread; // started by the first request
};

}
