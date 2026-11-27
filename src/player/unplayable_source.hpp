#pragma once

#include "player/media_source.hpp"
#include "player/session.hpp"

#include <mutex>
#include <string>

namespace tegu {

// The source of a file that no plugin the player has plays. It fails at once with the reason.
class unplayable_source final : public media_source {
public:
	unplayable_source(session& s, source_host& host, std::wstring reason) : m_session(s), m_host(host), m_reason(std::move(reason)) {}

	void run() override {
		{
			std::lock_guard lock(m_session.info_mutex);
			m_session.error = m_reason;
		}
		m_host.notify();
	}

	void abort() override {}

private:
	session& m_session;
	source_host& m_host;
	std::wstring m_reason;
};

}
