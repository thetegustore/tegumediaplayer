#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::lame_vbr, 0},
	{quality_kind::lame_vbr, 2},
	{quality_kind::lame_vbr, 4},
	{quality_kind::lame_vbr, 6},
	{quality_kind::bit_rate, 320},
	{quality_kind::bit_rate, 256},
	{quality_kind::bit_rate, 192},
	{quality_kind::bit_rate, 160},
	{quality_kind::bit_rate, 128},
	{quality_kind::bit_rate, 96},
	{quality_kind::bit_rate, 64},
};

class mp3_format final : public export_format {
public:
	mp3_format() : export_format({"mp3", str::export_formats::mp3, L"mp3", "mp3", qualities, 1, true, true}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "libmp3lame";
		if (quality.kind == quality_kind::lame_vbr)
			setup.quality = quality.value;
		else
			setup.bit_rate = quality.value * 1000;
		return setup;
	}
};

}

const export_format& mp3_export_format() {
	static const mp3_format format;
	return format;
}

}
