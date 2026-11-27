#pragma once

#include "dsound/dsound_mixer.hpp"

namespace tegu::organya {

// The choices of the tuning setting, in order. OrgMaker 2 tunes notes to slightly different
// frequencies.
inline constexpr int tuning_default = 0;
inline constexpr int tuning_orgmaker_2 = 1;

// The choices of the note changes setting, in order. In OrgMaker 1.0 and 1.1 a note of another pitch
// than the one before it stays on the same one of the channel's two sounds, so in the same octave it
// carries on the wave of the note before it instead of starting it over.
inline constexpr int note_changes_default = 0;
inline constexpr int note_changes_orgmaker_1 = 1;

// How the plugin plays songs. The player fills the struct in from its options window.
struct options {
	// The UTF-8 path of the .wdb file to play songs with, or empty for the default one, which the
	// plugin holds
	const char* soundbank = "";

	// Notes start and change at their exact step, instead of at the start of the next 10 ms pass of
	// DirectSound's mixing
	bool high_precision = false;

	// The index into interpolation_modes of how the mixer reads the waves between their samples
	int interpolation = 0;

	// The rest are behaviors of other Organya players, for songs written for them, as organya.h by
	// Strultz reproduces them.

	// The index into volume_scales of the levels volumes are computed at
	int volume_levels = 0;

	// A tuning_* value, the choice of how notes are tuned
	int tuning = tuning_default;

	// A note_changes_* value, the choice of how a note after another one starts
	int note_changes = note_changes_default;

	// OrgMaker 1.0 and 1.1: a volume change while a channel plays no note changes the volume of a
	// note two channels on
	bool volume_bug_1_0 = false;

	// Cave Story: pizzicato notes sustain like other notes
	bool cs_pizzicato_bug = false;

	// Cave Story and OrgView: a channel's volume applies only while the channel has events left, so
	// its last volume change does nothing, and channels start at volume 0
	bool cs_volume_bug = false;

	// Cave Story: the drum channels play Cave Story's six drums whatever the song asks for, and the
	// last two drum channels stay silent
	bool cs_percussion = false;

	// Volume and pan changes jump instead of sliding over 4 ms, which clicks
	bool no_volume_ramp = false;

	// A sound plays on with the looping of its latest Play call, even when that call came before the
	// sound's first 10 ms pass, which DirectSound ignores
	bool no_loop_bug = false;
};

// The interpolations, in the order of the setting's choices
inline constexpr dsound::interpolation_mode interpolation_modes[] = {
	dsound::interpolation_mode::lagrange,
	dsound::interpolation_mode::sinc,
	dsound::interpolation_mode::linear,
	dsound::interpolation_mode::nearest,
};

// What volumes are multiplied by, over 127, in the order of the setting's choices: Cave Story's, then
// OrgMaker's, which plays much louder
inline constexpr int volume_scales[] = {100, 127};

}
