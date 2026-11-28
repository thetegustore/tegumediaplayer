#include "util/number_steps.hpp"

#include <cassert>

namespace tegu {

int step_to_multiple(int value, int step, int steps) {
	assert(value >= 0 && step > 0);
	if (steps == 0)
		return value;
	int multiple = steps > 0 ? value / step : (value + step - 1) / step;
	return (multiple + steps) * step;
}

}
