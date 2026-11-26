#include "memory_report.hpp"

#include <windows.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>

#include <cstdio>

using Microsoft::WRL::ComPtr;

namespace tegu {

void print_memory(const char* label) {
	PROCESS_MEMORY_COUNTERS_EX counters = {sizeof(counters)};
	GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));

	DXGI_QUERY_VIDEO_MEMORY_INFO local = {}, system = {};
	ComPtr<IDXGIFactory1> factory;
	ComPtr<IDXGIAdapter1> adapter;
	ComPtr<IDXGIAdapter3> adapter3;
	if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumAdapters1(0, &adapter)) && SUCCEEDED(adapter.As(&adapter3))) {
		adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local);
		adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &system);
	}

	constexpr double mb = 1024.0 * 1024.0;
	std::printf("%-28s private %6.1f MB  working set %6.1f MB  GPU %6.1f MB + %5.1f MB shared\n", label, counters.PrivateUsage / mb, counters.WorkingSetSize / mb, local.CurrentUsage / mb, system.CurrentUsage / mb);
}

}
