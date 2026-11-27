#pragma once

namespace tegu {

enum class seek_mode {
	exact, // shows the frame at the target time
	fast,  // shows the keyframe before the target, or the frame 1 s before it when the keyframe is further back, for scrubbing
};

// How far before its target a fast seek may land, in seconds. Files with sparse keyframes, down to one
// for the whole file, would otherwise show a frame far from where the user points.
inline constexpr double fast_seek_window = 1.0;

}
