#pragma once

namespace tegu {

// Volume as the player takes it: 0 is silent, 1 plays the file at its own level, and higher values
// amplify it, with no upper limit.

// The volume in whole percent, as the control bar shows it
int volume_percent(float volume);

// The volume the given number of steps up or down from the current one. Each step goes to the next
// multiple of step_percent, so a volume between two multiples first lands on one of them. The
// result is never below 0.
float step_volume(float volume, int step_percent, int steps);

}
