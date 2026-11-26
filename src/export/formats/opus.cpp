#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_rate, 256},
	{quality_kind::bit_rate, 192},
	{quality_kind::bit_rate, 160},
	{quality_kind::bit_rate, 128},
	{quality_kind::bit_rate, 96},
	{quality_kind::bit_rate, 64},
	{quality_kind::bit_rate, 48},
	{quality_kind::bit_rate, 32},
};

class opus_format final : public export_format {
public:
	opus_format() : export_format({"opus", str::export_formats::opus, L"opus", "opus", qualities, 3, true, false}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "libopus";
		setup.bit_rate = quality.value * 1000;
		return setup;
	}
};

}

const export_format& opus_export_format() {
	static const opus_format format;
	return format;
}

}
