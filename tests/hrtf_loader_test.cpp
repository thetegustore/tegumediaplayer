// Loading HRTF sets on the loader's own thread: a request returns at once, the set arrives later, a
// file that doesn't load gives the bundled set, and the same request again keeps the loaded set.

#include "audio/hrtf_loader.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/wait.hpp"

#include <windows.h>

#include <chrono>

using namespace tegu;

namespace {

std::shared_ptr<const hrtf_set> wait_for_set(const hrtf_loader& loader, const hrtf_set* other_than = nullptr) {
	std::shared_ptr<const hrtf_set> set;
	bool loaded = test::wait_until([&] {
		set = loader.current();
		return set && set.get() != other_than;
	});
	return loaded ? set : nullptr;
}

// Loading the bundled set takes about 100 ms, and asking for it doesn't wait for that
void a_request_returns_before_the_set_loads() {
	hrtf_loader loader;
	CHECK(loader.current() == nullptr);
	auto start = std::chrono::steady_clock::now();
	loader.request(L"");
	double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	CHECK(ms < 20);
	std::shared_ptr<const hrtf_set> set = wait_for_set(loader);
	CHECK(set && set->sample_rate() == 48000);
}

void a_file_that_doesnt_load_gives_the_bundled_set() {
	hrtf_loader loader;
	loader.request(L"Z:\\missing\\set.sofa");
	std::shared_ptr<const hrtf_set> set = wait_for_set(loader);
	CHECK(set && set->sample_rate() == 48000);
}

void the_same_request_again_keeps_the_loaded_set() {
	hrtf_loader loader;
	loader.request(L"");
	std::shared_ptr<const hrtf_set> first = wait_for_set(loader);
	loader.request(L"");
	Sleep(300);
	CHECK(first && loader.current() == first);
}

// A set stays until the set of the next request has loaded
void a_new_request_replaces_the_set_once_it_has_loaded() {
	hrtf_loader loader;
	loader.request(L"");
	std::shared_ptr<const hrtf_set> first = wait_for_set(loader);
	loader.request(L"Z:\\missing\\set.sofa");
	CHECK(loader.current() == first);
	std::shared_ptr<const hrtf_set> second = wait_for_set(loader, first.get());
	CHECK(second && second != first);
}

}

int main() {
	const test::test_case tests[] = {
		{"a_request_returns_before_the_set_loads", a_request_returns_before_the_set_loads},
		{"a_file_that_doesnt_load_gives_the_bundled_set", a_file_that_doesnt_load_gives_the_bundled_set},
		{"the_same_request_again_keeps_the_loaded_set", the_same_request_again_keeps_the_loaded_set},
		{"a_new_request_replaces_the_set_once_it_has_loaded", a_new_request_replaces_the_set_once_it_has_loaded},
	};
	return test::run_tests(tests);
}
