#include "app/volume_steps.hpp"

#include "util/number_steps.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

int volume_percent(float volume) {
	return volume > 0 ? int(std::lround(volume * 100)) : 0;
}

float step_volume(float volume, int step_percent, int steps) {
	if (steps == 0)
		return volume;
	return float(std::max(0, step_to_multiple(volume_percent(volume), step_percent, steps))) / 100;
}

}
