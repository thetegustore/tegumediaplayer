#pragma once

#include <windows.h>

namespace tegu {

// Keeps the display or the system from going to sleep while set. The reason given shows in
// `powercfg /requests`.
class power_request {
public:
	enum class level { none, system, display };

	explicit power_request(const wchar_t* reason);
	~power_request();

	power_request(const power_request&) = delete;
	power_request& operator=(const power_request&) = delete;

	// The display level keeps the system awake too.
	void set(level wanted);

private:
	HANDLE m_request = INVALID_HANDLE_VALUE;
	level m_level = level::none;
};

}
