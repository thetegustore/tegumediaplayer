#include "plugins/plugin_process.hpp"

#include "player/clock.hpp"

#include <string>
#include <vector>

namespace tegu {

plugin_process::plugin_process(std::filesystem::path host_executable, std::filesystem::path plugin, plugin_timeouts timeouts)
	: m_host_executable(std::move(host_executable)), m_plugin(std::move(plugin)), m_timeouts(timeouts) {
	m_reply_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

plugin_process::~plugin_process() {
	stop();
	if (m_job)
		CloseHandle(m_job);
	if (m_reply_event)
		CloseHandle(m_reply_event);
}

bool plugin_process::running() const {
	return m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT;
}

bool plugin_process::start() {
	if (running())
		return true;
	close_handles();

	// The job ends the process when the player ends for any reason, and at once when the plugin
	// crashes, without Windows' error reporting
	if (!m_job) {
		m_job = CreateJobObjectW(nullptr, nullptr);
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
		if (!m_job || !SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
			return false;
	}

	// Pipes, with only the plugin process's ends inheritable
	SECURITY_ATTRIBUTES inherit = {sizeof(inherit), nullptr, TRUE};
	HANDLE command_read = nullptr, command_write = nullptr, reply_read = nullptr, reply_write = nullptr;
	if (!CreatePipe(&command_read, &command_write, &inherit, 0))
		return false;
	if (!CreatePipe(&reply_read, &reply_write, &inherit, 0)) {
		CloseHandle(command_read);
		CloseHandle(command_write);
		return false;
	}
	SetHandleInformation(command_write, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(reply_read, HANDLE_FLAG_INHERIT, 0);

	std::wstring command_line = L"\"" + m_host_executable.wstring() + L"\" " + plugin_host_argument + L" " + std::to_wstring(reinterpret_cast<uintptr_t>(command_read)) + L" " +
		std::to_wstring(reinterpret_cast<uintptr_t>(reply_write)) + L" \"" + m_plugin.wstring() + L"\"";

	// The process inherits only its own ends of the pipes. Another thread may start a plugin process at
	// the same time, and a process that inherited the other one's pipe would keep that pipe open after
	// the other process ended.
	HANDLE inherited[] = {command_read, reply_write};
	SIZE_T attributes_size = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &attributes_size);
	std::vector<uint8_t> attributes_memory(attributes_size);
	auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes_memory.data());
	bool initialized = InitializeProcThreadAttributeList(attributes, 1, 0, &attributes_size);
	bool listed = initialized && UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr);

	// Suspended, so that it can't start anything before it is in the job
	STARTUPINFOEXW startup = {};
	startup.StartupInfo.cb = sizeof(startup);
	startup.lpAttributeList = attributes;
	PROCESS_INFORMATION process = {};
	BOOL created = listed && CreateProcessW(m_host_executable.c_str(), command_line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
		&startup.StartupInfo, &process);
	if (initialized)
		DeleteProcThreadAttributeList(attributes);
	CloseHandle(command_read);
	CloseHandle(reply_write);
	if (!created) {
		CloseHandle(command_write);
		CloseHandle(reply_read);
		return false;
	}
	AssignProcessToJobObject(m_job, process.hProcess);
	ResumeThread(process.hThread);
	CloseHandle(process.hThread);

	m_process = process.hProcess;
	m_process_id = process.dwProcessId;
	m_from_process = reply_read;
	m_last_heartbeat = clock_time();
	m_reader = std::thread([this] { read_main(); });

	// The settings come before anything else the process hears
	std::lock_guard lock(m_send_mutex);
	m_to_process = command_write;
	std::vector<uint8_t> settings = pack_strings(m_settings);
	write_message(m_to_process, uint32_t(plugin_command::set_settings), settings.data(), uint32_t(settings.size()));
	return true;
}

bool plugin_process::send(plugin_command command, const void* payload, uint32_t size) {
	std::lock_guard lock(m_send_mutex);
	return m_to_process && write_message(m_to_process, uint32_t(command), payload, size);
}

void plugin_process::set_settings(std::vector<std::string> values) {
	std::lock_guard lock(m_send_mutex);
	m_settings = std::move(values);
	std::vector<uint8_t> payload = pack_strings(m_settings);
	if (m_to_process)
		write_message(m_to_process, uint32_t(plugin_command::set_settings), payload.data(), uint32_t(payload.size()));
}

std::optional<plugin_process::reply> plugin_process::wait_reply(HANDLE wake, DWORD timeout_ms) {
	ULONGLONG deadline = GetTickCount64() + timeout_ms;
	for (;;) {
		{
			std::lock_guard lock(m_mutex);
			if (!m_replies.empty()) {
				reply r = std::move(m_replies.front());
				m_replies.pop_front();
				if (m_replies.empty())
					ResetEvent(m_reply_event);
				return r;
			}
		}
		ULONGLONG now = GetTickCount64();
		if (!m_process || now >= deadline)
			return std::nullopt;
		HANDLE handles[3] = {m_reply_event, m_process, wake};
		DWORD result = WaitForMultipleObjects(wake ? 3 : 2, handles, FALSE, DWORD(deadline - now));
		if (result == WAIT_OBJECT_0)
			continue;
		// Replies the process sent before it ended still count
		std::lock_guard lock(m_mutex);
		if (!m_replies.empty())
			continue;
		return std::nullopt;
	}
}

bool plugin_process::missed_heartbeats() const {
	return clock_time() - m_last_heartbeat > m_timeouts.heartbeat_ms / 1000.0;
}

void plugin_process::kill() {
	if (m_process)
		TerminateProcess(m_process, 1);
	close_handles();
}

void plugin_process::stop() {
	if (running()) {
		send(plugin_command::quit);
		WaitForSingleObject(m_process, m_timeouts.quit_ms);
	}
	close_handles();
}

void plugin_process::read_main() {
	for (;;) {
		uint32_t type = 0;
		std::vector<uint8_t> payload;
		if (!read_message(m_from_process, type, payload))
			break;
		m_last_heartbeat = clock_time();
		if (type == uint32_t(plugin_reply::heartbeat))
			continue;
		std::lock_guard lock(m_mutex);
		m_replies.push_back({plugin_reply(type), std::move(payload)});
		SetEvent(m_reply_event);
	}
}

void plugin_process::close_handles() {
	{
		std::lock_guard lock(m_send_mutex);
		if (m_to_process)
			CloseHandle(m_to_process);
		m_to_process = nullptr;
	}

	// The reader thread stops once the process has ended and its end of the pipe is gone
	if (m_process && WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) {
		TerminateProcess(m_process, 1);
		WaitForSingleObject(m_process, INFINITE);
	}
	if (m_reader.joinable())
		m_reader.join();
	for (HANDLE* handle : {&m_from_process, &m_process}) {
		if (*handle)
			CloseHandle(*handle);
		*handle = nullptr;
	}
	m_process_id = 0;

	std::lock_guard lock(m_mutex);
	m_replies.clear();
	ResetEvent(m_reply_event);
}

}
