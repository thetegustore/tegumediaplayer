#pragma once

#include "midi/msgs/msgs.h"

#include <filesystem>
#include <memory>
#include <string>

namespace tegu::midi {

// The sound set in the DLS file, ready for a synth with the compatibility, or nothing after setting
// the reason when it can't be read or played
std::shared_ptr<const CDLSCollection> load_sound_set(const std::filesystem::path& path, const MsgsCompatibility& compatibility, std::string& error);

// The General MIDI sound set of Windows
std::filesystem::path windows_sound_set();

}
