#pragma once

#include <optional>
#include <string>
#include <vector>

namespace tegu {

struct audio_device {
	std::wstring id;   // the endpoint ID, which stays the same across restarts
	std::wstring name; // as Windows' sound settings show it
};

// The output devices that are plugged in and working. The calling thread must have COM initialized.
std::vector<audio_device> audio_devices();

// The output device Windows plays to by default, or nothing when there is none. The calling thread
// must have COM initialized.
std::optional<audio_device> default_audio_device();

}
