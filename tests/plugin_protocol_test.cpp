// Packing strings into a payload of the plugin protocol and reading them back

#include "plugins/plugin_protocol.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

void strings_read_back_as_packed() {
	std::vector<std::string> strings = {"1", "", std::string("a\0b", 3), "C:\\bank.wdb"};
	CHECK(unpack_strings(pack_strings(strings)) == strings);
	CHECK(unpack_strings(pack_strings({})) == std::vector<std::string>());
}

void a_cut_payload_reads_as_nothing() {
	std::vector<uint8_t> payload = pack_strings({"hello", "world"});
	payload.pop_back();
	CHECK(!unpack_strings(payload));
	CHECK(!unpack_strings(std::vector<uint8_t>{1, 0}));
}

}

int main() {
	const test::test_case tests[] = {
		{"strings_read_back_as_packed", strings_read_back_as_packed},
		{"a_cut_payload_reads_as_nothing", a_cut_payload_reads_as_nothing},
	};
	return test::run_tests(tests);
}
