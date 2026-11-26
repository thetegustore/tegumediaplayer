#include "update/release_fetch.hpp"

#include "version.hpp"

#include <memory>
#include <string>

#include <windows.h>
#include <winhttp.h>

namespace tegu {

namespace {

constexpr wchar_t host[] = L"api.github.com";
constexpr wchar_t latest_release_path[] = L"/repos/thetegustore/tegumediaplayer/releases/latest";
constexpr wchar_t user_agent[] = L"TeguMediaPlayer/" TEGU_VERSION_STRING; // the narrow version string joins the wide literal
constexpr wchar_t request_headers[] = L"Accept: application/vnd.github+json\r\n";
constexpr int timeout_ms = 10000;
constexpr size_t max_answer_bytes = 1 << 20;

struct handle_closer {
	void operator()(void* handle) const { WinHttpCloseHandle(handle); }
};
using handle = std::unique_ptr<void, handle_closer>;

}

std::optional<release> fetch_latest_release() {
	handle session(WinHttpOpen(user_agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session)
		return std::nullopt;
	WinHttpSetTimeouts(session.get(), timeout_ms, timeout_ms, timeout_ms, timeout_ms);

	handle connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0));
	if (!connection)
		return std::nullopt;
	handle request(WinHttpOpenRequest(connection.get(), L"GET", latest_release_path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
	if (!request)
		return std::nullopt;
	if (!WinHttpSendRequest(request.get(), request_headers, DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.get(), nullptr))
		return std::nullopt;

	DWORD status = 0;
	DWORD status_size = sizeof(status);
	if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX) || status != 200)
		return std::nullopt;

	std::string answer;
	for (;;) {
		char buffer[4096];
		DWORD read = 0;
		if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &read))
			return std::nullopt;
		if (read == 0)
			break;
		answer.append(buffer, read);
		if (answer.size() > max_answer_bytes)
			return std::nullopt;
	}
	return parse_release(answer);
}

}
