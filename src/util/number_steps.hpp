#pragma once

namespace tegu {

// The value the given number of steps up or down from the current one. Each step goes to the next
// multiple of step, so a value between two multiples first lands on one of them. Zero steps keep
// the value. Values below 0 and a step below 1 aren't allowed.
int step_to_multiple(int value, int step, int steps);

}
