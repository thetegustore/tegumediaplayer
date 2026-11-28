// Describing files without playing them, with a plugin in a process of its own that ends when idle,
// and the files left alone. The describer has the test plugin and the FFmpeg plugin, which tries
// any file. The test executable runs the plugin processes too, as the player does, with
// plugin_host_argument.
//
//   media_describer_test <folder holding tegu_test_plugin.dll> <folder of the test media>

#include "player/media_describer.hpp"
#include "plugins/plugin_host.hpp"
#include "plugins/plugin_protocol.hpp"

#include "support/bundled_plugins.hpp"
#include "support/check.hpp"
#include "support/child_processes.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "support/wait.hpp"

#include <objbase.h>

#include <cmath>
#include <cstdio>
#include <cwchar>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;
std::filesystem::path media_folder;

constexpr UINT described_message = WM_APP + 7;

// The player's own, with a short idle time, so the idle plugin process ends during the test
constexpr plugin_timeouts timeouts = [] {
	plugin_timeouts t;
	t.idle_ms = 1000;
	return t;
}();

// A describer with the test plugin, posting to a hidden window, and a folder for files
struct fixture {
	HWND window = nullptr;
	test::temporary_folder folder;
	std::unique_ptr<media_describer> describer;

	fixture() {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		describer = std::make_unique<media_describer>(window, described_message, executable, timeouts);
		std::vector<plugin_description> plugins = find_plugins(plugin_folder);
		std::vector<plugin_description> ffmpeg = test::ffmpeg_plugin();
		plugins.insert(plugins.end(), ffmpeg.begin(), ffmpeg.end());
		describer->set_plugins(std::move(plugins));
	}

	~fixture() {
		describer.reset();
		DestroyWindow(window);
	}

	std::wstring test_file(const wchar_t* name, const char* mode) {
		std::filesystem::path path = folder.path / name;
		test::write_text(path, std::string("TEGUTEST ") + mode);
		return path.wstring();
	}

	// The descriptions once there are as many, with the message they come with
	std::vector<media_describer::description> wait_for(size_t count) {
		std::vector<media_describer::description> done;
		test::wait_until([&] {
			MSG msg;
			while (done.size() < count && PeekMessageW(&msg, window, described_message, described_message, PM_REMOVE)) {
				std::vector<media_describer::description> taken = describer->take();
				done.insert(done.end(), taken.begin(), taken.end());
			}
			return done.size() >= count;
		});
		return done;
	}
};

void the_ffmpeg_plugin_gives_the_tags_and_length() {
	fixture f;
	f.describer->request((media_folder / "tagged.m4a").wstring());
	auto done = f.wait_for(1);
	CHECK(done.size() == 1 && done[0].info);
	CHECK(done[0].info && tag_value(*done[0].info, L"title") == L"A Title");
	CHECK(done.size() == 1 && std::isfinite(done[0].duration) && done[0].duration > 0);
}

// A plugin that shares its files with FFmpeg describes them once it is remembered for them
void a_remembered_plugin_describes_its_files() {
	fixture f;
	f.describer->set_file_handlers({{"tegutest", "tegu_test_plugin"}});
	f.describer->request(f.test_file(L"a.tegutest", "tone"));
	f.describer->request(f.test_file(L"b.tegutest", "songs"));
	auto done = f.wait_for(2);
	CHECK(done.size() == 2);
	CHECK(done.size() == 2 && done[0].info && tag_value(*done[0].info, L"Title") == L"tone");
	CHECK(done.size() == 2 && done[1].info && tag_value(*done[1].info, L"Title") == L"songs");
	CHECK(done.size() == 2 && done[1].info && done[1].info->sub_tracks.size() > 1);
}

// The user would have to choose between the plugin and FFmpeg, so the file isn't opened
void a_file_that_needs_a_choice_is_left_alone() {
	fixture f;
	std::wstring path = f.test_file(L"a.tegutest", "tone");
	f.describer->request(path);
	auto done = f.wait_for(1);
	CHECK(done.size() == 1 && done[0].path == path && !done[0].info);
	CHECK(test::running_child_processes() == 0);
}

void a_file_that_cant_be_read_has_no_description() {
	fixture f;
	f.describer->set_file_handlers({{"tegutest", "tegu_test_plugin"}});
	f.describer->request((f.folder.path / "missing.mkv").wstring());
	f.describer->request(f.test_file(L"no.tegutest", "fail_open"));
	auto done = f.wait_for(2);
	CHECK(done.size() == 2 && !done[0].info && !done[1].info);
}

void the_plugin_process_ends_when_idle() {
	fixture f;
	f.describer->set_file_handlers({{"tegutest", "tegu_test_plugin"}});
	f.describer->request(f.test_file(L"a.tegutest", "tone"));
	CHECK(f.wait_for(1).size() == 1);
	CHECK(test::running_child_processes() == 1);
	CHECK(test::wait_until([] { return test::running_child_processes() == 0; }));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 3) {
		std::fprintf(stderr, "usage: media_describer_test <folder holding tegu_test_plugin.dll> <folder of the test media>\n");
		return 2;
	}
	plugin_folder = argv[1];
	media_folder = argv[2];
	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
		return 1;
	const test::test_case tests[] = {
		{"the_ffmpeg_plugin_gives_the_tags_and_length", the_ffmpeg_plugin_gives_the_tags_and_length},
		{"a_remembered_plugin_describes_its_files", a_remembered_plugin_describes_its_files},
		{"a_file_that_needs_a_choice_is_left_alone", a_file_that_needs_a_choice_is_left_alone},
		{"a_file_that_cant_be_read_has_no_description", a_file_that_cant_be_read_has_no_description},
		{"the_plugin_process_ends_when_idle", the_plugin_process_ends_when_idle},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
