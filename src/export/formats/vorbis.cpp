#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::quality, 10},
	{quality_kind::quality, 8},
	{quality_kind::quality, 6},
	{quality_kind::quality, 5},
	{quality_kind::quality, 4},
	{quality_kind::quality, 2},
	{quality_kind::quality, 0},
};

class vorbis_format final : public export_format {
public:
	// Ogg files keep their tags in the audio stream, and FFmpeg's Ogg muxer takes no cover art
	vorbis_format() : export_format({"vorbis", str::export_formats::vorbis, L"ogg", "ogg", qualities, 3, true, false}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "libvorbis";
		setup.quality = quality.value;
		return setup;
	}
};

}

const export_format& vorbis_export_format() {
	static const vorbis_format format;
	return format;
}

}
