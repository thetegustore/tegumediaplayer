#include "export/formats/formats.hpp"

#include "ui_strings.hpp"

namespace tegu {

namespace {

constexpr quality_choice qualities[] = {
	{quality_kind::bit_depth, 16},
	{quality_kind::bit_depth, 24},
	{quality_kind::bit_depth, 32},
};

class wav_format final : public export_format {
public:
	wav_format() : export_format({"wav", str::export_formats::wav, L"wav", "wav", qualities, 0, true, false}) {}

	encoder_setup setup(const quality_choice& quality) const override {
		encoder_setup setup;
		setup.bits = quality.value;
		setup.encoder = quality.value == 16 ? "pcm_s16le" : quality.value == 24 ? "pcm_s24le" : "pcm_f32le";
		return setup;
	}
};

}

const export_format& wav_export_format() {
	static const wav_format format;
	return format;
}

}
