#pragma once

namespace tegu {

enum class seek_mode {
	exact, // shows the frame at the target time
	fast,  // shows the keyframe before the target, or the frame 1 s before it when the keyframe is further back, for scrubbing
};

}
