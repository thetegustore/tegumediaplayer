#include "app/volume_steps.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace tegu {

int volume_percent(float volume) {
	return volume > 0 ? int(std::lround(volume * 100)) : 0;
}

float step_volume(float volume, int step_percent, int steps) {
	assert(step_percent > 0);
	if (steps == 0)
		return volume;
	int percent = volume_percent(volume);
	int multiple = steps > 0 ? percent / step_percent : (percent + step_percent - 1) / step_percent;
	int target = std::max(0, (multiple + steps) * step_percent);
	return float(target) / 100;
}

}
