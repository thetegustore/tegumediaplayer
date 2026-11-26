#include "organya/soundbank.hpp"

#include "organya/byte_reader.hpp"
#include "util/file_bytes.hpp"

#include <cstring>

// The bytes of default.wdb from organya.h, built into the plugin
extern const uint8_t tegu_organya_default_soundbank[];
extern const size_t tegu_organya_default_soundbank_size;

namespace tegu::organya {

std::optional<soundbank> read_soundbank(std::span<const uint8_t> bytes) {
	byte_reader in(bytes);
	soundbank bank;
	auto waves = in.take(bank.waves.size());
	if (in.cut_short())
		return std::nullopt;
	std::memcpy(bank.waves.data(), waves.data(), waves.size());

	for (std::vector<uint8_t>& drum : bank.drums) {
		uint32_t size = in.read(4);
		auto samples = in.take(size);
		if (in.cut_short())
			return std::nullopt;
		drum.assign(samples.begin(), samples.end());
	}
	return bank;
}

std::optional<soundbank> load_soundbank(const std::filesystem::path& path) {
	std::optional<std::vector<uint8_t>> bytes = read_file_bytes(path);
	return bytes ? read_soundbank(*bytes) : std::nullopt;
}

const soundbank& builtin_soundbank() {
	static const soundbank bank = *read_soundbank({tegu_organya_default_soundbank, tegu_organya_default_soundbank_size});
	return bank;
}

}
