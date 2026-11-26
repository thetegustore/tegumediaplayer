// Reading Organya soundbanks, and the one the plugin holds

#include "organya/soundbank.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

using namespace tegu;
using namespace tegu::organya;

namespace {

// A soundbank whose waves count up from 0 and whose drum i holds i + 1 samples of value i
std::vector<uint8_t> counting_soundbank() {
	std::vector<uint8_t> bytes(wave_count * wave_size);
	for (size_t i = 0; i < bytes.size(); i++)
		bytes[i] = uint8_t(i);
	for (size_t i = 0; i < drum_count; i++) {
		uint32_t size = uint32_t(i + 1);
		for (int b = 0; b < 4; b++)
			bytes.push_back(uint8_t(size >> (8 * b)));
		bytes.insert(bytes.end(), size, uint8_t(i));
	}
	return bytes;
}

void reads_waves_and_drums() {
	std::optional<soundbank> bank = read_soundbank(counting_soundbank());
	CHECK(bank.has_value());
	if (!bank)
		return;
	CHECK(bank->waves[0] == 0 && bank->waves[1] == 1 && bank->waves[255] == -1 && bank->waves[256] == 0);
	CHECK(bank->drums[0] == std::vector<uint8_t>{0});
	CHECK(bank->drums[41] == std::vector<uint8_t>(42, 41));
}

void refuses_a_soundbank_that_is_cut_short() {
	std::vector<uint8_t> bytes = counting_soundbank();
	bytes.pop_back();
	CHECK(!read_soundbank(bytes));
	bytes.resize(wave_count * wave_size - 1);
	CHECK(!read_soundbank(bytes));
}

void loads_a_file() {
	test::temporary_folder folder;
	std::vector<uint8_t> bytes = counting_soundbank();
	test::write_text(folder.path / L"bank.wdb", std::string(bytes.begin(), bytes.end()));
	std::optional<soundbank> bank = load_soundbank(folder.path / L"bank.wdb");
	CHECK(bank && bank->drums[3].size() == 4);
	CHECK(!load_soundbank(folder.path / L"missing.wdb"));
}

// Cave Story's waves, and its drums where Cave Story plays them from
void holds_cave_storys_soundbank() {
	const soundbank& bank = builtin_soundbank();
	CHECK(bank.waves[0] == 0 && bank.waves[1] == -2 && bank.waves[2] == -4);
	for (size_t drum : {0, 2, 4, 5, 6, 8})
		CHECK(!bank.drums[drum].empty());
	CHECK(bank.drums[0].size() == 6024);
}

}

int main() {
	const test::test_case tests[] = {
		{"reads_waves_and_drums", reads_waves_and_drums},
		{"refuses_a_soundbank_that_is_cut_short", refuses_a_soundbank_that_is_cut_short},
		{"loads_a_file", loads_a_file},
		{"holds_cave_storys_soundbank", holds_cave_storys_soundbank},
	};
	return test::run_tests(tests);
}
