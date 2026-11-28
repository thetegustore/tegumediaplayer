// A plugin in a folder of its own with a DLL it imports beside it: the player finds the plugin there,
// and the plugin's process loads it with that DLL, which isn't next to this program. The plugin
// process is this program, run with plugin_host_argument.
//
//   plugin_dependency_test <folder holding tegu_test_dependent_plugin>

#include "export/plugin_pcm_source.hpp"
#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cwchar>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;

// The folder holds the plugin's own folder, and the DLL beside the plugin isn't taken for one
void a_plugin_in_a_folder_of_its_own_is_found() {
	std::vector<plugin_description> plugins = find_plugins(plugin_folder);
	CHECK(plugins.size() == 1);
	if (plugins.empty())
		return;
	CHECK(plugins[0].name == "Tegu test dependent plugin");
	CHECK(plugins[0].path == plugin_folder / L"tegu_test_dependent_plugin" / L"tegu_test_dependent_plugin.dll");
}

void the_plugin_loads_with_the_dll_beside_it() {
	CHECK(!std::filesystem::exists(test::executable_path().parent_path() / L"tegu_test_dependency.dll"));
	CHECK(std::filesystem::exists(plugin_folder / L"tegu_test_dependent_plugin" / L"tegu_test_dependency.dll"));
	std::vector<plugin_description> plugins = find_plugins(plugin_folder);
	if (plugins.empty())
		return;
	test::temporary_folder folder;
	std::filesystem::path file = folder.path / L"song.tgdep";
	test::write_text(file, "dependent");
	std::string error;
	std::unique_ptr<plugin_pcm_source> source = plugin_pcm_source::open(test::executable_path(), plugins[0], {}, file.wstring(), 0, -1, error);
	CHECK(source != nullptr);
	if (!source) {
		std::fprintf(stderr, "  %s\n", error.c_str());
		return;
	}
	bool titled = false;
	for (const auto& [key, value] : source->metadata().tags)
		titled = titled || (key == "title" && value == "from the dependency");
	CHECK(titled);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: plugin_dependency_test <folder holding tegu_test_dependent_plugin>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"a_plugin_in_a_folder_of_its_own_is_found", a_plugin_in_a_folder_of_its_own_is_found},
		{"the_plugin_loads_with_the_dll_beside_it", the_plugin_loads_with_the_dll_beside_it},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
