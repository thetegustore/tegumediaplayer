// How a plugin's frames on the GPU follow the player's device. A stand-in for the player hands out
// the devices, and the tests take the frames from the session's queue themselves.
//
//   plugin_source_device_test <folder holding tegu_test_plugin.dll>

#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_host.hpp"
#include "plugins/plugin_source.hpp"
#include "video/d3d11_device.hpp"

#include "support/check.hpp"
#include "support/device_host.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cwchar>
#include <mutex>

using namespace tegu;
using Microsoft::WRL::ComPtr;

namespace {

std::filesystem::path plugin_folder;

using test::device_host;

ComPtr<ID3D11Device> new_device() {
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	create_video_device(nullptr, device, context);
	return device;
}

// The device of a frame on the GPU, which for a plugin's frame is the device of its texture
ID3D11Device* frame_device(const AVFrame* frame) {
	if (frame->format != AV_PIX_FMT_D3D11 || frame->hw_frames_ctx)
		return nullptr;
	ComPtr<ID3D11Device> device;
	reinterpret_cast<ID3D11Texture2D*>(frame->data[0])->GetDevice(&device);
	return device.Get(); // the texture keeps its device
}

// A file of the test plugin, playing in its process, read on a thread of its own
struct fixture {
	test::temporary_folder folder;
	device_host host;
	std::unique_ptr<session> s;
	std::unique_ptr<plugin_process> process;
	std::unique_ptr<plugin_source> source;
	std::thread reader;

	explicit fixture(const char* mode) {
		std::filesystem::path path = folder.path / L"file.tegutest";
		test::write_text(path, std::string("TEGUTEST ") + mode);
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		s = std::make_unique<session>(path.wstring(), 0, std::vector<std::string>{}, nullptr);
		process = std::make_unique<plugin_process>(executable, plugin_folder / L"tegu_test_plugin.dll", plugin_timeouts{});
		source = std::make_unique<plugin_source>(*s, host, *process, "Tegu test plugin");
	}

	~fixture() {
		s->abort = true;
		source->abort();
		s->request_cv.notify_all();
		if (reader.joinable())
			reader.join();
	}

	void start() {
		reader = std::thread([this] { source->run(); });
	}

	void switch_device() {
		{
			std::lock_guard lock(s->request_mutex);
			s->device_switch_pending = true;
		}
		s->request_cv.notify_all();
	}

	// Takes frames from the queue until one of the stream's current serial arrives on the device.
	// Returns false when none does within the time.
	bool frame_arrives_on(ID3D11Device* device, double seconds) {
		for (int i = 0; i < int(seconds * 100); i++) {
			while (queued_frame* f = s->video_frames.peek()) {
				bool found = f->serial == s->video_serial && frame_device(f->frame) == device;
				s->video_frames.pop();
				if (found)
					return true;
			}
			Sleep(10);
		}
		return false;
	}

	std::wstring error() {
		std::lock_guard lock(s->info_mutex);
		return s->error;
	}
};

void frames_arrive_on_the_players_device() {
	fixture f("gpu_bgra");
	ComPtr<ID3D11Device> device = new_device();
	f.host.set_device(device);
	f.start();
	CHECK(f.frame_arrives_on(device.Get(), 4));
}

void a_new_device_opens_the_file_again_on_it() {
	fixture f("gpu_bgra");
	ComPtr<ID3D11Device> first = new_device();
	f.host.set_device(first);
	f.start();
	CHECK(f.frame_arrives_on(first.Get(), 4));

	ComPtr<ID3D11Device> second = new_device();
	f.host.set_device(second);
	f.switch_device();
	CHECK(f.frame_arrives_on(second.Get(), 4));
	CHECK(f.error().empty());
}

void the_same_device_leaves_the_file_alone() {
	fixture f("gpu_bgra");
	ComPtr<ID3D11Device> device = new_device();
	f.host.set_device(device);
	f.start();
	CHECK(f.frame_arrives_on(device.Get(), 4));

	int serial = f.s->video_serial;
	f.switch_device();
	CHECK(f.frame_arrives_on(device.Get(), 4));
	CHECK(f.s->video_serial == serial);
}

void frames_in_memory_stay_on_a_new_device() {
	fixture f("tone");
	f.host.set_device(new_device());
	f.start();
	CHECK(f.frame_arrives_on(nullptr, 4));

	int serial = f.s->video_serial;
	f.host.set_device(new_device());
	f.switch_device();
	CHECK(f.frame_arrives_on(nullptr, 4));
	CHECK(f.s->video_serial == serial);
}

void gpu_frames_without_a_device_fail_to_open() {
	fixture f("gpu_bgra");
	f.start();
	for (int i = 0; i < 400 && f.error().empty(); i++)
		Sleep(10);
	CHECK(f.error() == L"the test file needs a graphics card");
	CHECK(!f.s->opened);
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: plugin_source_device_test <folder holding tegu_test_plugin.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"frames_arrive_on_the_players_device", frames_arrive_on_the_players_device},
		{"a_new_device_opens_the_file_again_on_it", a_new_device_opens_the_file_again_on_it},
		{"the_same_device_leaves_the_file_alone", the_same_device_leaves_the_file_alone},
		{"frames_in_memory_stay_on_a_new_device", frames_in_memory_stay_on_a_new_device},
		{"gpu_frames_without_a_device_fail_to_open", gpu_frames_without_a_device_fail_to_open},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
