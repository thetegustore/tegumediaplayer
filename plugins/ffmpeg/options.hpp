#pragma once

namespace tegu::ffmpeg_plugin {

// How the plugin plays files. The player fills the struct in from its options window.
struct options {
	// Video decodes on the graphics card where the card and the stream allow it
	bool hardware_decoding = true;
};

}
