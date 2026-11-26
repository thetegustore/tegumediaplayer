// Reading text resources, which this test has from the program's license resources

#include "util/resource_text.hpp"

#include "resource.h"
#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

void reads_the_resource_as_text() {
	std::wstring text = resource_text(GetModuleHandleW(nullptr), IDR_LICENSE_NLOHMANN_JSON);
	CHECK(text.starts_with(L"MIT License"));
	CHECK(text.find(L"Niels Lohmann") != std::wstring::npos);
}

void missing_resource_gives_nothing() {
	CHECK(resource_text(GetModuleHandleW(nullptr), 9999).empty());
	CHECK(resource_text(GetModuleHandleW(nullptr), IDI_APP).empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"reads_the_resource_as_text", reads_the_resource_as_text},
		{"missing_resource_gives_nothing", missing_resource_gives_nothing},
	};
	return test::run_tests(tests);
}
