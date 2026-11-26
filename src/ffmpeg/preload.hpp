#pragma once

#include <thread>

namespace tegu {

// Loads the delay-loaded FFmpeg DLLs on a background thread, so the first file opens without
// waiting for them while the window still appears before they load. When a DLL is missing or
// doesn't match the build, the player names it in a message box and exits.
class ffmpeg_preload {
public:
	ffmpeg_preload();
	~ffmpeg_preload();

	ffmpeg_preload(const ffmpeg_preload&) = delete;
	ffmpeg_preload& operator=(const ffmpeg_preload&) = delete;

private:
	std::thread m_thread;
};

}
