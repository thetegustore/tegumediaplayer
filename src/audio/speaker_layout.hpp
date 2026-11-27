#pragma once

#include <tegu/abi.h>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tegu {

// The speaker of each channel of audio, in the order the channels come
using speaker_layout = std::vector<tegu_speaker>;

// The speaker a plugin's number names, or TEGU_SPEAKER_UNKNOWN for a number that names none
tegu_speaker speaker_of_number(int64_t number);

// The speakers of a WAVEFORMATEXTENSIBLE channel mask, in the order of its bits
speaker_layout speakers_of_mask(uint32_t mask);

// The layout FFmpeg gives the channel count when nothing names the speakers, which plugins from
// before speaker lists meant with a channel mask of 0. A count FFmpeg has no layout for gets
// speakers of unknown position.
speaker_layout usual_layout(int channels);

// The name of the layout from tegu/layouts.h with the same speakers, in any order, or empty
std::string_view layout_name(std::span<const tegu_speaker> speakers);

// The speakers of the layout of the name in tegu/layouts.h, or empty for a name it lacks
speaker_layout layout_of_name(std::string_view name);

// The layout's name, or else the short name of each speaker, such as "FL FR LFE"
std::string describe_layout(std::span<const tegu_speaker> speakers);

// A speaker's short name, such as "FL", as FFmpeg gives it, or "unknown"
std::string_view speaker_short_name(tegu_speaker speaker);

// Whether the player plays the speaker's channel. A channel of unknown position stays silent.
bool has_position(tegu_speaker speaker);

// Which side of the listener a speaker sits on: -1 for left, +1 for right, 0 for center or unknown
int speaker_side(tegu_speaker speaker);

// The speakers to mix into for a device with the reported layout, when the user may have overridden
// the layout with a named layout from tegu/layouts.h. Always returns the same channel count as
// reported.
speaker_layout resolve_output_speakers(std::span<const tegu_speaker> reported, std::string_view chosen_name);

}
