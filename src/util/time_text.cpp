#include "util/time_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace tegu {

std::wstring format_time(double seconds, bool hours) {
	if (std::isnan(seconds))
		return L"--:--";
	auto total = static_cast<long long>(std::max(seconds, 0.0));
	wchar_t text[32];
	if (hours)
		swprintf(text, std::size(text), L"%lld:%02lld:%02lld", total / 3600, total / 60 % 60, total % 60);
	else
		swprintf(text, std::size(text), L"%lld:%02lld", total / 60, total % 60);
	return text;
}

}
