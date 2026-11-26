#pragma once

#include "midi/msgs/msgs.h"
#include "midi/options.hpp"
#include "midi/song.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

namespace tegu::midi {

inline constexpr uint32_t sample_rate = MsgsDevice::SampleRate;

// A song as the plugin streams it through the Microsoft GS Wavetable Synth, as a sequencer sends
// it to the synth's MIDI device: blocks of audio with the frames of the song they start at, and
// seeks after which the song plays on as it would have if it had played to there
class stream {
public:
	// The sound set has to be one load_sound_set gave for the compatibility of the options
	stream(std::shared_ptr<const song> song, std::shared_ptr<const CDLSCollection> sound_set, const options& options);

	// Frames from the start of the song to where it stops without repeat: at its end once no note
	// sounds any longer, or after the longest tail the options allow
	uint64_t length() const { return m_length; }

	// Renders up to the frames into out as interleaved stereo and sets start to the frame of the
	// song they start at. Returns how many it rendered, which is 0 only at the end. While repeat is
	// on, a block ends at the song's loop end and the next starts at its loop start.
	size_t read(float* out, size_t frames, uint64_t& start);

	// Goes to the frame of the song. While repeat is on, a frame past the loop end goes to as far
	// past the loop start.
	void seek(uint64_t frame);

	void set_repeat(bool repeat);

private:
	// Where the times of the frames read go back by a loop
	struct loop_jump {
		uint64_t frame;  // the first frame of the next time through the loop
		uint64_t offset; // what to take from the frames from there on to get the song's frames
	};

	void restart();
	void send_due_messages();
	bool at_end() const;
	bool render_pass();

	std::shared_ptr<const song> m_song;
	std::shared_ptr<const CDLSCollection> m_sound_set;
	MsgsCompatibility m_compatibility;
	bool m_exact_timing;

	std::vector<uint64_t> m_event_frames;
	uint64_t m_end_frame;
	uint64_t m_loop_end_time;
	uint64_t m_loop_start_frame;
	uint64_t m_loop_end_frame;
	size_t m_loop_first; // the first event of the loop
	size_t m_loop_last;  // the first event after the loop
	uint64_t m_length = 0;
	bool m_repeat = false;

	// The synth and where it is. Rendered frames come out MsgsDevice::PrimeFrames after the frames
	// of the song the messages sent then are for.
	std::unique_ptr<MsgsDevice> m_device;
	size_t m_next = 0;        // the event to send next
	uint64_t m_pass = 0;      // passes of the audio engine so far
	uint64_t m_offset = 0;    // added to the events' frames on the current time through the loop
	STIME m_last_stamp = 0;   // the time of the last message sent
	std::deque<loop_jump> m_jumps;
	uint64_t m_read_offset = 0; // taken from the frames read to get the song's frames

	// The last pass rendered, which starts at a frame that is negative for the frames before the
	// song starts
	std::vector<int16_t> m_samples;
	int64_t m_pass_start = 0;
	size_t m_pass_read = 0; // frames of it read already
};

}
