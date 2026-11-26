#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_rate, 320},
	{quality_kind::bit_rate, 256},
	{quality_kind::bit_rate, 192},
	{quality_kind::bit_rate, 160},
	{quality_kind::bit_rate, 128},
	{quality_kind::bit_rate, 96},
	{quality_kind::bit_rate, 64},
};

// AAC in an MP4 container, which the iPod muxer writes with the .m4a name
class aac_format final : public export_format {
public:
	aac_format() : export_format({"aac", str::export_formats::aac, L"m4a", "ipod", qualities, 2, true, true}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "aac";
		setup.bit_rate = quality.value * 1000;
		return setup;
	}
};

}

const export_format& aac_export_format() {
	static const aac_format format;
	return format;
}

}
