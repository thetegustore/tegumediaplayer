#include "midi/sound_set.hpp"

#include "midi/msgs/msgs.h"
#include "util/file_bytes.hpp"
#include "util/utf8.hpp"

#include <format>
#include <optional>
#include <vector>

namespace tegu::midi {

std::shared_ptr<const CDLSCollection> load_sound_set(const std::filesystem::path& path, const MsgsCompatibility& compatibility, std::string& error) {
	std::optional<std::vector<uint8_t>> bytes = read_file_bytes(path);
	if (!bytes) {
		error = std::format("the sound set {} can't be read", to_utf8(path.wstring()));
		return nullptr;
	}

	// A sound set the synth can't take, such as one with stereo waves, fails as the device opens
	auto sound_set = std::make_shared<CDLSCollection>();
	auto device = std::make_unique<MsgsDevice>();
	if (sound_set->Load(*bytes) < 0 || device->Open(*sound_set, compatibility) < 0) {
		error = std::format("{} isn't a DLS sound set the synth can play", to_utf8(path.wstring()));
		return nullptr;
	}
	return sound_set;
}

std::filesystem::path windows_sound_set() {
	wchar_t system[MAX_PATH] = {};
	GetSystemDirectoryW(system, MAX_PATH);
	return std::filesystem::path(system) / L"drivers" / L"gm.dls";
}

}
