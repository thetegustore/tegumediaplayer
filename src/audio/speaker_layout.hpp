#pragma once

#include <tegu/abi.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tegu {

// The speaker of each channel of audio, in the order the channels come
using speaker_layout = std::vector<tegu_speaker>;

// Ambisonic audio layout, apart from speaker positions
struct ambisonic_format {
	int order = 0; // 0 when not ambisonic, 1..3+ for ambisonics
	tegu_ambisonic_order_scheme ordering = TEGU_AMBISONIC_ORDER_NONE;
	tegu_ambisonic_normalization normalization = TEGU_AMBISONIC_NORM_NONE;
	bool extra_stereo = false; // head-locked stereo pair after the (order + 1)^2 channels

	int ambisonic_channels() const { return order > 0 ? (order + 1) * (order + 1) : 0; }
	int total_channels() const { return ambisonic_channels() + (extra_stereo ? 2 : 0); }
	bool active() const { return order > 0; }

	bool operator==(const ambisonic_format&) const = default;
};

// Human-readable description of an ambisonic layout, such as "1st order ambisonics (ACN, SN3D)"
std::string describe_ambisonic(const ambisonic_format& ambisonic);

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

// Whether the speaker is a low-frequency effects channel
bool is_lfe(tegu_speaker speaker);

// A spherical direction around the listener in SOFA coordinates: azimuth counter-clockwise from
// front, so +90 is left and -90 is right, and elevation up from the horizontal plane, so +90 is
// overhead
struct direction {
	float azimuth_deg = 0;
	float elevation_deg = 0;
};

// The angle between two directions along the sphere, in degrees from 0 to 180
double angle_between(const direction& a, const direction& b);

// The nominal direction of a speaker, or none for a channel without one, such as LFE, binaural and
// unknown
std::optional<direction> speaker_direction(tegu_speaker speaker);

// Whether the layout is already binaural (rendered for headphones)
bool is_binaural_layout(std::span<const tegu_speaker> speakers);

// Which side of the listener a speaker sits on: -1 for left, +1 for right, 0 for center or unknown
int speaker_side(tegu_speaker speaker);

// The speakers to mix into for a device with the reported layout, when the user may have overridden
// the layout with a named layout from tegu/layouts.h. Always returns the same channel count as
// reported. A chosen layout with fewer channels puts each speaker on the device channel of the same
// speaker, or else on the free channel nearest to it, and leaves the other channels silent. A chosen
// layout with more channels than the device has is ignored.
speaker_layout resolve_output_speakers(std::span<const tegu_speaker> reported, std::string_view chosen_name);

}
