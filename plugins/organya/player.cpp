#include "organya/player.hpp"

#include <algorithm>
#include <cassert>
#include <span>
#include <vector>

// Organya as Cave Story's source code (Organya.cpp) plays songs, with the behaviors of other players
// as organya.h by Strultz reproduces them

namespace tegu::organya {

namespace {

// The samples of each octave's sound for one period of the wave. The higher octaves take every
// second, fourth or further sample of the wave.
constexpr int octave_wave_sizes[8] = {256, 256, 128, 128, 64, 32, 16, 8};

// The frequencies of the notes from C to B of the octave the waves play in at their sound's rate
constexpr int note_frequencies[12] = {262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494};
constexpr double alternate_note_frequencies[12] = {
	261.6255653006, 277.18263097687, 293.66476791741, 311.12698372208, 329.62755691287, 349.228231433,
	369.99442271163, 391.99543598175, 415.30469757995, 440, 466.16376151809, 493.88330125612,
};

// The level of each pan position, of 512, with 256 in the middle
constexpr int pan_levels[13] = {0, 43, 86, 129, 172, 215, 256, 297, 340, 383, 426, 469, 512};

// The drums of Cave Story's first six drum channels
constexpr uint8_t cave_story_drums[6] = {0, 2, 5, 6, 4, 8};

// The rate Organya creates its sounds at, which plays only until a note sets its frequency
constexpr uint32_t sound_rate = 22050;

int32_t mixer_pan(uint8_t pan) {
	return (pan_levels[pan] - 256) * 10;
}

}

bool player::playable(const song& song) {
	return song.repeat_end > 0;
}

player::player(std::shared_ptr<const song> song, const soundbank& bank, const options& options) :
	m_song(std::move(song)),
	m_mixer({
		.high_precision = options.high_precision,
		.gain_slides = !options.no_volume_ramp,
		.loop_bug = !options.no_loop_bug,
		.interpolation = interpolation_modes[std::clamp(options.interpolation, 0, int(std::size(interpolation_modes)) - 1)],
	}),
	m_volume_scale(volume_scales[std::clamp(options.volume_levels, 0, int(std::size(volume_scales)) - 1)]),
	m_alternate_tuning(options.tuning == tuning_orgmaker_2),
	m_note_change_1_0(options.note_changes == note_changes_orgmaker_1),
	m_volume_bug_1_0(options.volume_bug_1_0),
	m_cs_pizzicato_bug(options.cs_pizzicato_bug),
	m_cs_volume_bug(options.cs_volume_bug),
	m_step_frames(uint64_t(m_song->step_ms) * dsound::output_rate / 1000),
	m_end(m_song->repeat_end),
	m_repeat_start(std::clamp(m_song->repeat_start, 0, m_song->repeat_end - 1)) {
	assert(playable(*m_song));

	// Cave Story makes its drums before a song's sounds, which decides the order the mixer adds the
	// voices of sounds that first play in the same pass
	for (size_t i = 0; i < drum_channels; i++) {
		size_t drum = m_song->channels[melody_channels + i].instrument;
		if (options.cs_percussion) {
			if (i >= std::size(cave_story_drums))
				continue;
			drum = cave_story_drums[i];
		}
		const std::vector<uint8_t>& samples = bank.drums[drum];
		if (samples.empty())
			continue;
		m_drums[i].sound = m_mixer.add_sound(samples, dsound::sample_format::u8, 1, sound_rate);
		m_drums[i].has_sound = true;
	}

	// Each octave's sound holds one period of the wave. Pizzicato notes play their sound once, so
	// their sounds hold 4 periods in the lowest octave and 4 more in each octave up.
	for (size_t i = 0; i < melody_channels; i++) {
		const channel& c = m_song->channels[i];
		std::span<const int8_t> wave(bank.waves.data() + c.instrument * wave_size, wave_size);
		for (size_t octave = 0; octave < octaves; octave++) {
			size_t period = size_t(octave_wave_sizes[octave]);
			std::vector<uint8_t> samples(c.pizzicato ? period * (4 + octave * 4) : period);
			size_t stride = wave_size / period;
			for (size_t k = 0; k < samples.size(); k++)
				samples[k] = uint8_t(wave[(k * stride) % wave_size] + 0x80);
			for (size_t& sound : m_melody[i].sounds[octave])
				sound = m_mixer.add_sound(samples, dsound::sample_format::u8, 1, sound_rate);
		}
	}

	if (m_cs_volume_bug) {
		for (melody_channel& m : m_melody)
			m.volume = 0;
		for (drum_channel& d : m_drums)
			d.volume = 0;
	}
	go_to(0);
}

bool player::ended() const {
	return m_frames_to_step == 0 && m_position >= m_end && !m_repeat;
}

void player::set_repeat(bool repeat) {
	m_repeat = repeat;
	repeat_if_at_end();
}

size_t player::render(float* out, size_t frames) {
	size_t done = 0;
	while (done < frames && !ended()) {
		if (m_frames_to_step == 0) {
			step();
			m_frames_to_step = m_step_frames;
		}

		size_t chunk = size_t(std::min<uint64_t>(frames - done, m_frames_to_step));
		m_mixer.render(out + done * 2, chunk);
		done += chunk;
		m_frame += chunk;
		m_frames_to_step -= chunk;

		if (m_frames_to_step == 0 && m_position >= m_end && m_repeat) {
			repeat_if_at_end();
			break;
		}
	}
	return done;
}

// Each channel goes on at its first event at the position or after it
void player::go_to(int32_t position) {
	m_position = position;
	auto first_event = [&](const channel& c) {
		auto found = std::find_if(c.events.begin(), c.events.end(), [&](const event& e) { return e.position >= position; });
		return size_t(found - c.events.begin());
	};
	for (size_t i = 0; i < melody_channels; i++)
		m_melody[i].next_event = first_event(m_song->channels[i]);
	for (size_t i = 0; i < drum_channels; i++)
		m_drums[i].next_event = first_event(m_song->channels[melody_channels + i]);
}

void player::repeat_if_at_end() {
	if (m_frames_to_step != 0 || m_position < m_end || !m_repeat)
		return;
	go_to(m_repeat_start);
	m_frame = repeat_start();
	m_repeated = true;
}

void player::step() {
	for (size_t i = 0; i < melody_channels; i++) {
		melody_channel& m = m_melody[i];
		const channel& c = m_song->channels[i];
		if (m.next_event < c.events.size() && c.events[m.next_event].position == m_position) {
			play_melody_event(i, c.events[m.next_event]);
			m.next_event++;
		}

		// A note that ends plays out the period of its wave and stops. Pizzicato notes play out
		// by themselves.
		if (m.steps_left == 0) {
			if (m.pitch != unchanged && (!c.pizzicato || m_cs_pizzicato_bug)) {
				m_mixer.play(m.sounds[m.pitch / 12][m.twin], false);
				m.pitch = unchanged;
			}
		} else {
			m.steps_left--;
		}

		if (m_cs_volume_bug && m.next_event < c.events.size() && m.pitch != unchanged)
			apply_melody_volume(i);
	}

	// The OrgMaker 1.0 volume bug of a channel that plays no note comes after the volume of every
	// channel, or the channel two on would put its own volume back at once
	if (m_cs_volume_bug && m_volume_bug_1_0) {
		for (size_t i = 0; i < melody_channels; i++) {
			if (m_melody[i].next_event < m_song->channels[i].events.size() && m_melody[i].pitch == unchanged)
				apply_melody_volume(i);
		}
	}

	for (size_t i = 0; i < drum_channels; i++) {
		drum_channel& d = m_drums[i];
		const channel& c = m_song->channels[melody_channels + i];
		if (d.next_event < c.events.size() && c.events[d.next_event].position == m_position) {
			play_drum_event(i, c.events[d.next_event]);
			d.next_event++;
		}
		if (m_cs_volume_bug && d.next_event < c.events.size() && d.has_sound)
			m_mixer.set_volume(d.sound, mixer_volume(d.volume));
	}

	m_position++;
}

void player::play_melody_event(size_t channel, const event& e) {
	melody_channel& m = m_melody[channel];
	const bool sustains = !m_song->channels[channel].pizzicato || m_cs_pizzicato_bug;

	if (e.pitch != unchanged) {
		// The note before plays out its wave, and the new note starts on the other sound of its
		// octave, which starts its wave over without a click
		if (m.pitch != unchanged) {
			if (sustains)
				m_mixer.play(m.sounds[m.pitch / 12][m.twin], false);
			if (!m_note_change_1_0 || m.pitch == e.pitch)
				m.twin ^= 1;
		}

		m.pitch = e.pitch;
		m.steps_left = e.length;
		for (size_t octave = 0; octave < octaves; octave++) {
			uint32_t frequency = uint32_t(note_frequency(channel, octave, e.pitch));
			for (size_t sound : m.sounds[octave])
				m_mixer.set_frequency(sound, frequency);
		}
		m_mixer.play(m.sounds[m.pitch / 12][m.twin], sustains);
	}

	if (e.volume != unchanged) {
		m.volume = e.volume;
		if (!m_cs_volume_bug)
			apply_melody_volume(channel);
	}

	if (e.pan != unchanged) {
		m.pan = e.pan;
		if (m.pitch != unchanged)
			m_mixer.set_pan(m.sounds[m.pitch / 12][m.twin], mixer_pan(m.pan));
	}
}

void player::play_drum_event(size_t channel, const event& e) {
	drum_channel& d = m_drums[channel];
	if (e.volume != unchanged)
		d.volume = e.volume;
	if (e.pan != unchanged)
		d.pan = e.pan;
	if (!d.has_sound)
		return;

	// A drum starts over from its first sample
	if (e.pitch != unchanged) {
		m_mixer.stop(d.sound);
		m_mixer.set_position(d.sound, 0);
		m_mixer.set_frequency(d.sound, uint32_t(e.pitch) * 800 + 100);
		m_mixer.play(d.sound, false);
	}
	if (e.volume != unchanged && !m_cs_volume_bug)
		m_mixer.set_volume(d.sound, mixer_volume(d.volume));
	if (e.pan != unchanged)
		m_mixer.set_pan(d.sound, mixer_pan(d.pan));
}

void player::apply_melody_volume(size_t channel) {
	const melody_channel& m = m_melody[channel];
	if (m.pitch != unchanged) {
		m_mixer.set_volume(m.sounds[m.pitch / 12][m.twin], mixer_volume(m.volume));
		return;
	}

	// OrgMaker 1.0 looked up the sound of no note, whose pitch of 255 reaches past the channel's
	// octaves into those of the channel two on
	if (m_volume_bug_1_0) {
		size_t octave = unchanged / 12;
		size_t target = channel + octave / octaves;
		if (target < melody_channels)
			m_mixer.set_volume(m_melody[target].sounds[octave % octaves][m.twin], mixer_volume(m.volume));
	}
}

int32_t player::mixer_volume(uint8_t volume) const {
	return (volume * m_volume_scale / 127 - 255) * 8;
}

// The sound of each octave plays its period at the note's frequency times the octave's multiple
// of the lowest octave, an eighth for the lowest. The finetune adds to the rate of the sound.
int64_t player::note_frequency(size_t channel, size_t octave, uint8_t pitch) const {
	int finetune = int(m_song->channels[channel].finetune) - 1000;
	int size = octave_wave_sizes[octave];
	if (m_alternate_tuning)
		return int64_t(size * alternate_note_frequencies[pitch % 12] * (1 << octave) / 8 + finetune);
	return size * note_frequencies[pitch % 12] * (1 << octave) / 8 + finetune;
}

}
