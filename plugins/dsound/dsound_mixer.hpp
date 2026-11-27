#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace tegu::dsound {

// The rate the mixer mixes at. DirectSound mixes at the output device's rate, and this is the rate
// its behavior was read and measured at.
inline constexpr int output_rate = 48000;

// DirectSound mixes in passes of 10 ms, and the calls made during a pass take effect at the next one
inline constexpr int pass_frames = output_rate / 100;

enum class sample_format {
	u8,  // unsigned 8-bit
	s16, // signed 16-bit
};

// How the mixer reads a sound between its frames when it plays at another rate than the mixer's
enum class interpolation_mode {
	lagrange, // DirectSound's 4-point Lagrange cubic
	sinc,     // an 8-point Lanczos-windowed sinc
	linear,
	nearest,
};

struct mixer_settings {
	// Calls take effect at the next frame rendered instead of at the next 10 ms pass
	bool high_precision = false;

	// Volume and pan changes slide over 4 ms, as in DirectSound. Without the slides they jump, which
	// clicks.
	bool gain_slides = true;

	// A Play call on a sound that Play started and that hasn't mixed a pass yet keeps whether the
	// sound loops, as in DirectSound. Without the bug the latest call decides.
	bool loop_bug = true;

	interpolation_mode interpolation = interpolation_mode::lagrange;
};

// Mixes sound buffers as DirectSound does on Windows Vista and later, where it mixes every buffer
// in software, into 32-bit float stereo at output_rate. The mixer reproduces DirectSound's own
// resampler, its volume and pan steps, its gain slides and the order it adds voices in, so the
// output matches what Windows plays to the float rounding. Another interpolation than Lagrange
// trades that match for another sound.
//
// The mixer always uses the resampler DirectSound switches every buffer to after the first
// SetFrequency call that moves a buffer's rate by more than 1/500, and leaves out the audio
// engine's converter it uses before that.
//
// The results depend on float arithmetic as written, so the mixer builds without fused
// multiply-add contraction and without fast math. A copy of a mixer is a snapshot of its state,
// which shares the sample data of its sounds with the original.
class mixer {
public:
	explicit mixer(const mixer_settings& settings = {});

	// Adds a sound buffer of the frames in the bytes, interleaved for two channels, at the sample
	// rate. Returns the sound's ID for the other calls, which counts up from 0 in the order the
	// sounds were added.
	size_t add_sound(std::span<const uint8_t> bytes, sample_format format, int channels, uint32_t sample_rate);

	// IDirectSoundBuffer::Play and Stop. Play on a sound that is playing only changes whether it
	// loops, and with the loop bug not before the sound has mixed.
	void play(size_t sound, bool loop);
	void stop(size_t sound);

	// IDirectSoundBuffer::SetCurrentPosition, in frames. The frames the resampler has read already
	// play out first.
	void set_position(size_t sound, size_t frame);

	// IDirectSoundBuffer::SetFrequency, SetVolume and SetPan. The frequency is in Hz, and 0 sets the
	// sound's own rate. A frequency outside 100 to 200000 Hz changes nothing, as DirectSound
	// refuses it. The volume is in hundredths of a decibel from -10000 to 0, and the pan from -10000
	// for the left side only to 10000 for the right side only.
	void set_frequency(size_t sound, uint32_t hz);
	void set_volume(size_t sound, int32_t volume);
	void set_pan(size_t sound, int32_t pan);

	// Mixes the frames into out as interleaved stereo, cut off at full scale, and carries on from
	// the previous call.
	void render(float* out, size_t frames);

private:
	// The frames before a pass's input that the widest interpolation reads
	static constexpr int history_frames = 8;

	struct sound_state {
		std::shared_ptr<const std::vector<uint8_t>> data; // interleaved samples
		sample_format format = sample_format::u8;
		int channels = 1;
		size_t frames = 0;
		uint32_t native_rate = 0;

		// What the calls ask for, which the next pass takes up
		bool want_playing = false;
		bool want_looping = false;
		bool started = false; // the sound has mixed since Play started it
		bool want_position = false;
		size_t want_position_to = 0;
		float ratio = 0; // output rate / frequency, in float as DirectSound computes it
		int32_t volume = 0;
		int32_t pan = 0;

		// The voice, which the sound gets when it first plays and keeps through stops
		bool connected = false;
		uint64_t connection = 0; // later connections mix first
		bool playing = false;
		bool looping = false;

		// The resampler
		size_t cursor = 0;        // the next frame the voice reads
		float src_ratio = 0;      // the ratio the last pass took up
		float phase = 0;          // between frames
		int64_t index = 0;        // where the next pass starts in its input: 0 or -1
		float history[history_frames][2] = {}; // the last frames read, oldest first

		// The gain matrix
		float gain[2] = {};   // applied to the next frame
		float target[2] = {}; // the gains the volume and pan ask for
		float slide_step[2] = {};
		int slide_left = 0;   // frames
		bool target_changed = false;
		bool gain_mixed = false; // the voice has mixed once, and slides to new gains from then on
	};

	// Resamples the frames of a pass from the sound's channels into out
	template <typename Sample, int Channels>
	static void resample_pass(sound_state& s, float* out, int frames, interpolation_mode mode);
	void resample(sound_state& s, float* out, int frames) const;
	static void update_target(sound_state& s);

	void take_up(sound_state& s);
	void apply_gains(sound_state& s, const float* in, int frames, bool accumulate);
	void mix_pass(int frames);

	mixer_settings m_settings;
	std::vector<sound_state> m_sounds;
	std::vector<size_t> m_order; // the playing sounds of the pass, in the order they mix
	uint64_t m_connections = 0;
	float m_pass_mix[pass_frames * 2] = {};
	int m_pass_length = 0; // frames in m_pass_mix
	int m_pass_used = 0;   // frames of it already rendered
};

}
