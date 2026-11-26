#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_depth, 16},
	{quality_kind::bit_depth, 24},
	{quality_kind::bit_depth, 32},
};

class aiff_format final : public export_format {
public:
	aiff_format() : export_format({"aiff", str::export_formats::aiff, L"aiff", "aiff", qualities, 0, true, false}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.bits = quality.value;

		// Without an ID3 chunk the container holds only a few of the tags
		setup.muxer_options.emplace_back("write_id3v2", "1");
		setup.encoder = quality.value == 16 ? "pcm_s16be" : quality.value == 24 ? "pcm_s24be" : "pcm_f32be";
		return setup;
	}
};

}

const export_format& aiff_export_format() {
	static const aiff_format format;
	return format;
}

}
