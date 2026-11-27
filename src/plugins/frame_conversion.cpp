#include "plugins/frame_conversion.hpp"

#include <algorithm>
#include <cstring>

namespace tegu {

namespace {

// Whether the descriptor is a little-endian format of Y, U and V at the depth with the layout of
// planes and samples the format has
bool fits(const AVPixFmtDescriptor* d, const video_format& format, int depth) {
	constexpr uint64_t unreadable = AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_FLOAT | AV_PIX_FMT_FLAG_BAYER | AV_PIX_FMT_FLAG_RGB;
	if ((d->flags & unreadable) || d->nb_components != 3 || d->log2_chroma_w != format.chroma_shift_x || d->log2_chroma_h != format.chroma_shift_y)
		return false;
	const AVComponentDescriptor& y = d->comp[0];
	const AVComponentDescriptor& cb = d->comp[1];
	const AVComponentDescriptor& cr = d->comp[2];
	int bytes = depth > 8 ? 2 : 1;
	if (y.depth != depth || cb.depth != depth || cr.depth != depth || cb.shift != y.shift || cr.shift != y.shift)
		return false;
	if (y.plane != 0 || y.step != bytes || y.offset != 0)
		return false;
	if (format.layout == TEGU_LAYOUT_PLANAR)
		return cb.plane == 1 && cr.plane == 2 && cb.step == bytes && cr.step == bytes && cb.offset == 0 && cr.offset == 0;
	return cb.plane == 1 && cr.plane == 1 && cb.step == 2 * bytes && cr.step == 2 * bytes && cb.offset == 0 && cr.offset == bytes;
}

uint32_t read_sample(const uint8_t* p, int bytes) {
	return bytes == 2 ? uint32_t(p[0]) | uint32_t(p[1]) << 8 : p[0];
}

void write_sample(uint8_t* p, int bytes, uint32_t value) {
	p[0] = uint8_t(value);
	if (bytes == 2)
		p[1] = uint8_t(value >> 8);
}

}

std::optional<frame_conversion> plan_frame_conversion(const video_format& format) {
	if (format.gpu || !format.valid())
		return std::nullopt;
	frame_conversion c;
	if (format.layout == TEGU_LAYOUT_BGRA) {
		c.format = AV_PIX_FMT_BGRA;
		return c;
	}
	if (format.layout == TEGU_LAYOUT_X2BGR10) {
		c.format = AV_PIX_FMT_X2BGR10;
		return c;
	}

	for (int depth = format.depth; depth <= 16; depth++) {
		for (const AVPixFmtDescriptor* d = av_pix_fmt_desc_next(nullptr); d; d = av_pix_fmt_desc_next(d)) {
			if (!fits(d, format, depth))
				continue;
			c.format = av_pix_fmt_desc_get_id(d);
			c.depth = depth;
			c.shift = d->comp[0].shift;
			c.copies = depth == format.depth && c.shift == format.shift;
			return c;
		}
	}
	return std::nullopt;
}

void copy_frame_pixels(const video_format& format, const frame_conversion& conversion, const video_layout& layout, const uint8_t* pixels, AVFrame* frame) {
	int source_bytes = format.sample_bytes();
	int target_bytes = conversion.depth + conversion.shift > 8 ? 2 : 1;
	uint32_t value_mask = (1u << format.depth) - 1;
	int up = conversion.depth - format.depth;
	for (uint32_t p = 0; p < layout.plane_count; p++) {
		const uint8_t* source = pixels + layout.offsets[p];
		uint8_t* target = frame->data[p];
		auto target_row = size_t(frame->linesize[p]);
		if (conversion.copies) {
			size_t row = std::min<size_t>(target_row, layout.strides[p]);
			for (uint32_t y = 0; y < layout.rows[p]; y++)
				std::memcpy(target + size_t(y) * target_row, source + size_t(y) * layout.strides[p], row);
			continue;
		}
		size_t samples = std::min<size_t>(target_row / size_t(target_bytes), layout.strides[p] / size_t(source_bytes));
		for (uint32_t y = 0; y < layout.rows[p]; y++) {
			const uint8_t* in = source + size_t(y) * layout.strides[p];
			uint8_t* out = target + size_t(y) * target_row;
			for (size_t i = 0; i < samples; i++) {
				uint32_t value = (read_sample(in + i * size_t(source_bytes), source_bytes) >> format.shift) & value_mask;
				write_sample(out + i * size_t(target_bytes), target_bytes, (value << up) << conversion.shift);
			}
		}
	}
}

}
