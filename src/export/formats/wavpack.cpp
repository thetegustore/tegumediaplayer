#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_depth, 16},
	{quality_kind::bit_depth, 24},
	{quality_kind::bit_depth, 32},
};

class wavpack_format final : public export_format {
public:
	// FFmpeg's muxer for WavPack writes no tags
	wavpack_format() : export_format({"wavpack", str::export_formats::wavpack, L"wv", "wv", qualities, 0, false, false}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.encoder = "wavpack";
		setup.bits = quality.value;
		return setup;
	}
};

}

const export_format& wavpack_export_format() {
	static const wavpack_format format;
	return format;
}

}
