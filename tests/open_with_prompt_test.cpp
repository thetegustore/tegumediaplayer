// The window that asks which handler opens a file: what each button answers, cancelling, and the
// input it leaves alone. The window stays hidden and gets its messages sent directly.

#include "app/open_with_prompt.hpp"

#include "plugins/file_handlers.hpp"
#include "util/utf8.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <optional>

using namespace tegu;

namespace {

// A prompt over a hidden owner, recording its answers
struct fixture {
	HWND owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	open_with_prompt prompt;
	int answers = 0;
	std::optional<open_with_prompt::answer> last;

	fixture() {
		std::vector<open_with_prompt::handler> handlers = {{"openmpt", L"OpenMPT"}, {":ffmpeg", L"FFmpeg (built in)"}};
		prompt.create(GetModuleHandleW(nullptr), owner, L"song.xm", handlers, [this](std::optional<open_with_prompt::answer> a) {
			answers++;
			last = a;
		});
	}
	~fixture() { DestroyWindow(owner); }

	LRESULT send(UINT msg, WPARAM wp = 0, LPARAM lp = 0) { return SendMessageW(prompt.hwnd(), msg, wp, lp); }
	HWND list() const { return GetDlgItem(prompt.hwnd(), open_with_prompt::list_id); }
};

void lists_the_handlers_with_the_first_chosen() {
	fixture f;
	CHECK(SendMessageW(f.list(), LB_GETCOUNT, 0, 0) == 2);
	CHECK(SendMessageW(f.list(), LB_GETCURSEL, 0, 0) == 0);
	CHECK(!IsWindowVisible(f.prompt.hwnd()));
}

// The prompt lists the handlers in the order the player builds them: the claiming plugins by
// priority, a fallback plugin among them, then the built-in handler
void lists_claiming_plugins_by_priority_then_the_built_in_handler() {
	plugin_description high;
	high.path = L"C:\\plugins\\high.dll";
	high.name = "High";
	high.extensions = {"xm"};
	high.priority = 10;
	plugin_description any;
	any.path = L"C:\\plugins\\any.dll";
	any.name = "Any";
	any.fallback = true;
	any.priority = 5;
	std::vector<plugin_description> plugins = {high, any};

	std::vector<open_with_prompt::handler> handlers;
	for (const std::string& id : claiming_handlers(plugins, L"song.xm", {}))
		handlers.push_back({id, from_utf8(handler_name(id, plugins))});
	HWND owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	open_with_prompt prompt;
	prompt.create(GetModuleHandleW(nullptr), owner, L"song.xm", handlers, [](auto) {});
	HWND list = GetDlgItem(prompt.hwnd(), open_with_prompt::list_id);
	CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == 3);
	std::vector<std::wstring> shown;
	for (int i = 0; i < 3; i++) {
		std::wstring text(size_t(SendMessageW(list, LB_GETTEXTLEN, WPARAM(i), 0)), L'\0');
		SendMessageW(list, LB_GETTEXT, WPARAM(i), reinterpret_cast<LPARAM>(text.data()));
		shown.push_back(text);
	}
	CHECK(shown[0] == L"High" && shown[1] == L"Any" && shown[2] == from_utf8(handler_name(ffmpeg_id, plugins)));
	DestroyWindow(owner);
}

void just_once_answers_the_chosen_handler() {
	fixture f;
	f.send(WM_COMMAND, IDOK);
	CHECK(f.answers == 1 && f.last && f.last->handler == "openmpt" && !f.last->always);
	CHECK(!f.prompt.hwnd());
}

void always_answers_and_asks_to_remember() {
	fixture f;
	SendMessageW(f.list(), LB_SETCURSEL, 1, 0);
	f.send(WM_COMMAND, open_with_prompt::always_id);
	CHECK(f.answers == 1 && f.last && f.last->handler == ":ffmpeg" && f.last->always);
}

void a_double_click_is_just_once() {
	fixture f;
	SendMessageW(f.list(), LB_SETCURSEL, 1, 0);
	f.send(WM_COMMAND, MAKEWPARAM(open_with_prompt::list_id, LBN_DBLCLK), reinterpret_cast<LPARAM>(f.list()));
	CHECK(f.answers == 1 && f.last && f.last->handler == ":ffmpeg" && !f.last->always);
}

void cancel_escape_and_the_close_box_answer_nothing() {
	for (bool box : {false, true}) {
		fixture f;
		if (box)
			f.send(WM_CLOSE);
		else
			f.send(WM_COMMAND, IDCANCEL);
		CHECK(f.answers == 1 && !f.last);
		CHECK(!f.prompt.hwnd());
	}
}

void enter_is_just_once() {
	fixture f;
	CHECK(f.send(DM_GETDEFID) == MAKELRESULT(IDOK, DC_HASDEFID));
}

void other_input_is_left_alone() {
	fixture f;
	f.send(WM_KEYDOWN, VK_SPACE);
	f.send(WM_COMMAND, 999);
	f.send(WM_COMMAND, MAKEWPARAM(open_with_prompt::list_id, LBN_SELCHANGE), reinterpret_cast<LPARAM>(f.list()));
	CHECK(f.answers == 0);
	CHECK(IsWindow(f.prompt.hwnd()));
}

void destroying_the_object_answers_nothing() {
	int answers = 0;
	HWND owner = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	{
		open_with_prompt prompt;
		prompt.create(GetModuleHandleW(nullptr), owner, L"song.xm", {{":ffmpeg", L"FFmpeg (built in)"}}, [&](auto) { answers++; });
	}
	CHECK(answers == 0);
	DestroyWindow(owner);
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"lists_the_handlers_with_the_first_chosen", lists_the_handlers_with_the_first_chosen},
		{"lists_claiming_plugins_by_priority_then_the_built_in_handler", lists_claiming_plugins_by_priority_then_the_built_in_handler},
		{"just_once_answers_the_chosen_handler", just_once_answers_the_chosen_handler},
		{"always_answers_and_asks_to_remember", always_answers_and_asks_to_remember},
		{"a_double_click_is_just_once", a_double_click_is_just_once},
		{"cancel_escape_and_the_close_box_answer_nothing", cancel_escape_and_the_close_box_answer_nothing},
		{"enter_is_just_once", enter_is_just_once},
		{"other_input_is_left_alone", other_input_is_left_alone},
		{"destroying_the_object_answers_nothing", destroying_the_object_answers_nothing},
	};
	return test::run_tests(tests);
}
