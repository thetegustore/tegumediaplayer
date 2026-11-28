#include "audio/hrtf_loader.hpp"

namespace tegu {

hrtf_loader::~hrtf_loader() {
	{
		std::lock_guard lock(m_mutex);
		m_quit = true;
	}
	m_wake.notify_all();
	if (m_thread.joinable())
		m_thread.join();
}

void hrtf_loader::request(const std::wstring& path) {
	{
		std::lock_guard lock(m_mutex);
		if (m_requested == path)
			return;
		m_requested = path;
		m_waiting = path;
		if (!m_thread.joinable())
			m_thread = std::thread([this] { run(); });
	}
	m_wake.notify_all();
}

std::shared_ptr<const hrtf_set> hrtf_loader::current() const {
	std::lock_guard lock(m_mutex);
	return m_current;
}

void hrtf_loader::run() {
	for (;;) {
		std::wstring path;
		{
			std::unique_lock lock(m_mutex);
			m_wake.wait(lock, [&] { return m_quit || m_waiting; });
			if (m_quit)
				return;
			path = std::move(*m_waiting);
			m_waiting.reset();
		}

		std::string error;
		std::shared_ptr<const hrtf_set> set;
		if (!path.empty())
			set = hrtf_set::load_file(path, error);
		if (!set)
			set = hrtf_set::load_default(error);

		std::lock_guard lock(m_mutex);
		if (set)
			m_current = std::move(set);
	}
}

}
