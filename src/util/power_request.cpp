#include "util/power_request.hpp"

namespace tegu {

power_request::power_request(const wchar_t* reason) {
	REASON_CONTEXT context = {POWER_REQUEST_CONTEXT_VERSION, POWER_REQUEST_CONTEXT_SIMPLE_STRING};
	context.Reason.SimpleReasonString = const_cast<wchar_t*>(reason);
	m_request = PowerCreateRequest(&context);
}

power_request::~power_request() {
	if (m_request != INVALID_HANDLE_VALUE)
		CloseHandle(m_request);
}

void power_request::set(level wanted) {
	if (wanted == m_level || m_request == INVALID_HANDLE_VALUE)
		return;

	auto change = [&](POWER_REQUEST_TYPE type, bool was, bool now) {
		if (now && !was)
			PowerSetRequest(m_request, type);
		else if (was && !now)
			PowerClearRequest(m_request, type);
	};
	change(PowerRequestSystemRequired, m_level != level::none, wanted != level::none);
	change(PowerRequestDisplayRequired, m_level == level::display, wanted == level::display);
	m_level = wanted;
}

}
