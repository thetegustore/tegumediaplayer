#include "app/speed_steps.hpp"

#include "util/number_steps.hpp"

#include <algorithm>
#include <cmath>

namespace tegu {

double step_speed(double speed, int step_hundredths, int steps) {
	if (steps == 0)
		return speed;
	int hundredths = int(std::lround(std::max(speed, 0.0) * 100));
	return std::max(double(step_to_multiple(hundredths, step_hundredths, steps)) / 100, slowest_stepped_speed);
}

}
