// Which messages say that the system's color mode may have changed

#include "app/theme/dark_mode.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

LPARAM text(const wchar_t* s) {
	return reinterpret_cast<LPARAM>(s);
}

void the_color_set_and_system_colors_are_changes() {
	CHECK(is_color_change(WM_SETTINGCHANGE, text(L"ImmersiveColorSet")));
	CHECK(is_color_change(WM_SYSCOLORCHANGE, 0));
}

void other_settings_are_not() {
	CHECK(!is_color_change(WM_SETTINGCHANGE, text(L"Policy")));
	CHECK(!is_color_change(WM_SETTINGCHANGE, 0));
	CHECK(!is_color_change(WM_THEMECHANGED, 0));
	CHECK(!is_color_change(WM_PAINT, text(L"ImmersiveColorSet")));
}

}

int main() {
	const test::test_case tests[] = {
		{"the_color_set_and_system_colors_are_changes", the_color_set_and_system_colors_are_changes},
		{"other_settings_are_not", other_settings_are_not},
	};
	return test::run_tests(tests);
}
