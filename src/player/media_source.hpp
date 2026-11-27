#pragma once

#include "player/seek_mode.hpp"

struct ID3D11Device;

namespace tegu {

struct session;

// What a source asks of the player it plays for. Any of the source's threads may call it.
class source_host {
public:
	// The device that decodes video on the GPU, or null when there is none. Waits while the presenter
	// makes a new device, and returns early once the session aborts.
	virtual ID3D11Device* wait_for_device(const session& s) = 0;

	// Whether video should decode on the GPU where it can
	virtual bool hardware_decoding() const = 0;

	// Whether playback starts over at the end of the file
	virtual bool repeat() const = 0;

	// An audio stream started, so the audio output should play the session's audio frames.
	virtual void audio_started(session& s) = 0;

	// The shortest an audio frame in the queue should last, in seconds. A source merges shorter
	// decoded frames up to this length before it queues them.
	virtual double audio_frame_seconds() const = 0;

	// Discards the audio the output still holds, such as for a seek.
	virtual void flush_audio_output() = 0;

	// The title, the error or the ended state changed.
	virtual void notify() = 0;

	// The presenter should look at the frames again.
	virtual void wake_presenter() = 0;

	// Asks the source for a seek, as the user's seeks do.
	virtual void request_seek(session& s, double seconds, seek_mode mode) = 0;

protected:
	~source_host() = default;
};

// What reads a file and turns it into frames for the player.
//
// The player keeps everything about playback in the session: the frame queues, the clocks, the
// serials, the presenter, the audio output and the requests from the UI. A source fills the frame
// queues, tagging each frame with its stream's serial, publishes what the file holds in the session
// before it sets opened, and carries out the session's requests, such as seeks and audio track
// switches.
class media_source {
public:
	virtual ~media_source() = default;

	// Runs on the session's read thread until the session aborts. Stops any threads of its own
	// before it returns.
	virtual void run() = 0;

	// Wakes the source's threads after the session aborts, so run() returns soon. Runs on the UI
	// thread.
	virtual void abort() = 0;
};

}
