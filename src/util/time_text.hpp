#pragma once

#include <string>

namespace tegu {

// Whole seconds as minutes and seconds, such as "4:05", or with hours as "1:04:05". Negative times
// show as 0, and NAN as "--:--".
std::wstring format_time(double seconds, bool hours);

}
