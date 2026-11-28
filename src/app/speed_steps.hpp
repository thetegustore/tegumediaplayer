#pragma once

namespace tegu {

// Playback speed as the player takes it, with 1 for the media's own speed

// The slowest speed the speed slider and its steps go to, since speed 0 can't play
inline constexpr double slowest_stepped_speed = 0.01;

// The speed the given number of steps up or down from the current one, in steps of step_hundredths
// hundredths. Each step goes to the next multiple of the step, so a speed between two multiples
// first lands on one of them. The result is never below slowest_stepped_speed.
double step_speed(double speed, int step_hundredths, int steps);

}
