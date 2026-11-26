#pragma once

#include "organya/player.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tegu::organya {

// A song as the plugin streams it: blocks of audio with the frames of the song they start at, and
// seeks after which the song plays on as it would have if it had played to there
class stream {
public:
	stream(std::shared_ptr<const song> song, const soundbank& bank, const options& options);

	// Frames from the start of the song to its end
	uint64_t length() const { return m_player.length(); }

	// Renders up to the frames into out as interleaved stereo and sets start to the frame of the
	// song they start at. Returns how many it rendered, which is 0 only at the end. While repeat is
	// on, a block ends at the song's end and the next starts at its repeat start.
	size_t read(float* out, size_t frames, uint64_t& start);

	// Goes to the frame of the song, which is at most its length. Going to the length while repeat
	// is on goes to the repeat start.
	void seek(uint64_t frame);

	void set_repeat(bool repeat);

private:
	void keep_snapshot();

	player m_player;
	bool m_repeat = false;

	// Copies of the player on its first play through the song, the first at the start, in the
	// order of their frames
	std::vector<player> m_snapshots;
	std::vector<float> m_scratch; // for what a seek renders
};

}
