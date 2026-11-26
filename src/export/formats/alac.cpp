#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_depth, 16},
	{quality_kind::bit_depth, 24},
};

// Apple Lossless in an MP4 container, which the iPod muxer writes with the .m4a name
class alac_format final : public export_format {
public:
	alac_format() : export_format({"alac", str::export_formats::alac, L"m4a", "ipod", qualities, 0, true, true}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "alac";
		setup.bits = quality.value;
		return setup;
	}
};

}

const export_format& alac_export_format() {
	static const alac_format format;
	return format;
}

}
