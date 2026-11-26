#pragma once

#include "dsound/dsound_mixer.hpp"
#include "organya/options.hpp"
#include "organya/song.hpp"
#include "organya/soundbank.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace tegu::organya {

// Plays a song as Organya does, through DirectSound, into interleaved stereo at
// dsound::output_rate. The song goes back to its repeat start at its end while repeat is on, with
// its notes sounding on across the jump, and ends there otherwise.
//
// A copy of a player is a snapshot of its place in the song, which plays on the same from there.
class player {
public:
	// Whether the player can play the song: its end comes after its first step
	static bool playable(const song& song);

	// Plays the song with the soundbank's instruments and the options, except the options' soundbank
	player(std::shared_ptr<const song> song, const soundbank& bank, const options& options);

	// Frames from the start of the song to its end, and to its repeat start
	uint64_t length() const { return uint64_t(m_end) * m_step_frames; }
	uint64_t repeat_start() const { return uint64_t(m_repeat_start) * m_step_frames; }

	// The frame of the song the next render starts at
	uint64_t frame() const { return m_frame; }

	// Whether the song has gone back to its repeat start since the start of the song
	bool repeated() const { return m_repeated; }

	bool ended() const;

	// While repeat is on, the song goes back to its repeat start at its end instead of ending
	void set_repeat(bool repeat);

	// Renders up to the frames into out and returns how many it rendered, which is 0 only at the
	// end. It stops before the song goes back to its repeat start, so frame() tells where the rest
	// starts.
	size_t render(float* out, size_t frames);

private:
	static constexpr size_t octaves = 8;

	struct melody_channel {
		uint8_t pitch = unchanged; // of the note that plays, or unchanged for none
		uint8_t volume = default_volume;
		uint8_t pan = default_pan;
		size_t next_event = 0;
		uint32_t steps_left = 0; // of the note
		size_t twin = 0;         // which of each octave's two sounds the note plays on

		// The mixer's sounds of the channel's wave, two for each octave, so a note can start while
		// the note before it plays out its wave
		std::array<std::array<size_t, 2>, octaves> sounds = {};
	};

	struct drum_channel {
		uint8_t volume = default_volume;
		uint8_t pan = default_pan;
		size_t next_event = 0;
		bool has_sound = false; // the soundbank has the channel's drum
		size_t sound = 0;
	};

	void go_to(int32_t position);
	void step();
	void play_melody_event(size_t channel, const event& e);
	void play_drum_event(size_t channel, const event& e);
	void apply_melody_volume(size_t channel);
	int32_t mixer_volume(uint8_t volume) const;
	int64_t note_frequency(size_t channel, size_t octave, uint8_t pitch) const;
	void repeat_if_at_end();

	std::shared_ptr<const song> m_song;
	dsound::mixer m_mixer;
	int m_volume_scale; // the volume every channel's volume is scaled by, of 127

	// The behaviors of other players, as options names them
	bool m_alternate_tuning;
	bool m_note_change_1_0;
	bool m_volume_bug_1_0;
	bool m_cs_pizzicato_bug;
	bool m_cs_volume_bug;

	uint64_t m_step_frames;
	int32_t m_end;
	int32_t m_repeat_start;
	bool m_repeat = false;

	int32_t m_position = 0;        // the step that plays next
	uint64_t m_frame = 0;          // of the song
	uint64_t m_frames_to_step = 0; // until the next step plays
	bool m_repeated = false;

	std::array<melody_channel, melody_channels> m_melody;
	std::array<drum_channel, drum_channels> m_drums;
};

}
