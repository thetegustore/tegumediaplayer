#include "settings/app_state.hpp"

#include "util/text_compare.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

void remember_position(app_state& state, const std::wstring& path, double seconds, double duration) {
	std::erase_if(state.positions, [&](const file_position& p) { return equal_ignoring_case(p.path, path); });
	bool near_start = !(seconds >= resume_margin); // also for a position that isn't known
	bool near_end = !std::isnan(duration) && seconds > duration - resume_margin;
	if (near_start || near_end)
		return;
	state.positions.insert(state.positions.begin(), {path, int(seconds)});
	if (state.positions.size() > max_positions)
		state.positions.resize(max_positions);
}

int resume_position(const app_state& state, const std::wstring& path) {
	for (const file_position& p : state.positions) {
		if (equal_ignoring_case(p.path, path))
			return p.seconds;
	}
	return 0;
}

}
