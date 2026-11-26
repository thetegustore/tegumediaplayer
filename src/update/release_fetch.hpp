#pragma once

#include "update/release.hpp"

#include <optional>

namespace tegu {

// Asks GitHub for the latest release of the player. Blocks until GitHub answers or a timeout of
// some seconds passes, so call it off the UI thread. None when the request fails or the answer
// isn't a release.
std::optional<release> fetch_latest_release();

}
