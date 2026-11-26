#include "export/export_job.hpp"

#include <windows.h>
#include <objbase.h>

namespace tegu {

export_job::export_job(source_factory factory, const export_settings& settings, std::filesystem::path path, std::function<void()> finished) : m_callback(std::move(finished)) {
	m_thread = std::thread([this, factory = std::move(factory), settings, path = std::move(path)]() mutable { run(std::move(factory), settings, std::move(path)); });
}

export_job::~export_job() {
	m_progress.cancel = true;
	if (m_thread.joinable())
		m_thread.join();
}

export_result export_job::result() const {
	std::lock_guard lock(m_mutex);
	return m_result;
}

void export_job::run(source_factory factory, export_settings settings, std::filesystem::path path) {
	// Cover art is decoded with the Windows Imaging Component, a COM API
	HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	export_result result;
	std::string error;
	if (std::unique_ptr<pcm_source> source = factory(error))
		result = export_audio(*source, settings, path, m_progress);
	else
		result = {m_progress.cancel ? export_status::canceled : export_status::failed, error};
	if (SUCCEEDED(com))
		CoUninitialize();

	{
		std::lock_guard lock(m_mutex);
		m_result = std::move(result);
	}
	m_finished = true;
	if (m_callback)
		m_callback();
}

}
