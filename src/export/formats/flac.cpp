#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_depth, 16},
	{quality_kind::bit_depth, 24},
};

class flac_format final : public export_format {
public:
	flac_format() : export_format({"flac", str::export_formats::flac, L"flac", "flac", qualities, 0, true, true}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "flac";
		setup.bits = quality.value;
		return setup;
	}
};

}

const export_format& flac_export_format() {
	static const flac_format format;
	return format;
}

}
