#include "video/display_color.hpp"

namespace tegu {

namespace {

constexpr double default_hdr_peak = 1000;

// XYZ of a chromaticity at luminance 1
vec3 xyz(const AVCIExy& c) {
	double x = av_q2d(c.x);
	double y = av_q2d(c.y);
	return {x / y, 1, (1 - x - y) / y};
}

// Linear RGB to XYZ, by SMPTE RP 177
mat3 rgb_to_xyz(const AVColorPrimariesDesc& d) {
	vec3 r = xyz(d.prim.r), g = xyz(d.prim.g), b = xyz(d.prim.b);
	mat3 m = {r[0], g[0], b[0], r[1], g[1], b[1], r[2], g[2], b[2]};
	return multiply(m, diagonal(multiply(inverse(m), xyz(d.wp))));
}

// XYZ under one white point to XYZ under another
mat3 bradford(const AVCIExy& from, const AVCIExy& to) {
	constexpr mat3 cone = {0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296};
	vec3 f = multiply(cone, xyz(from));
	vec3 t = multiply(cone, xyz(to));
	return multiply(inverse(cone), multiply(diagonal({t[0] / f[0], t[1] / f[1], t[2] / f[2]}), cone));
}

double pq_peak(const color_description& source) {
	return source.peak > 0 ? source.peak : default_hdr_peak;
}

}

color_description describe_color(const AVFrame* frame) {
	color_description d;
	d.transfer = frame->color_trc;
	d.primaries = frame->color_primaries;
	if (const AVFrameSideData* sd = av_frame_get_side_data(frame, AV_FRAME_DATA_CONTENT_LIGHT_LEVEL))
		d.peak = reinterpret_cast<const AVContentLightMetadata*>(sd->data)->MaxCLL;
	if (d.peak <= 0) {
		if (const AVFrameSideData* sd = av_frame_get_side_data(frame, AV_FRAME_DATA_MASTERING_DISPLAY_METADATA)) {
			auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(sd->data);
			if (m->has_luminance && m->max_luminance.den)
				d.peak = av_q2d(m->max_luminance);
		}
	}
	return d;
}

bool is_hdr(AVColorTransferCharacteristic transfer) {
	return transfer == AVCOL_TRC_SMPTE2084 || transfer == AVCOL_TRC_ARIB_STD_B67;
}

color_conversion plan_conversion(const color_description& source, const display_output& output) {
	AVColorPrimaries from = source.primaries;
	if (!av_csp_primaries_desc_from_id(from))
		from = is_hdr(source.transfer) ? AVCOL_PRI_BT2020 : AVCOL_PRI_BT709;
	AVColorPrimaries to = output.hdr ? AVCOL_PRI_BT2020 : AVCOL_PRI_BT709;

	color_conversion c;
	double source_peak = output.sdr_white;
	if (source.transfer == AVCOL_TRC_SMPTE2084) {
		c.transfer = color_conversion::pq;
		source_peak = pq_peak(source);
	} else if (source.transfer == AVCOL_TRC_ARIB_STD_B67) {
		// HLG is display-referred, so on an HDR display it is shown for that display's peak
		c.transfer = color_conversion::hlg;
		c.hlg_peak = float(output.hdr ? output.peak : default_hdr_peak);
		source_peak = c.hlg_peak;
	} else {
		c.transfer = from == to && !output.hdr ? color_conversion::as_is : color_conversion::gamma;
	}

	// Brightness scales HDR video shown in HDR, and its peak with it, so tone mapping still keeps it
	// within the display's peak
	if (output.hdr && is_hdr(source.transfer)) {
		c.brightness = float(output.hdr_brightness);
		source_peak *= output.hdr_brightness;
	}
	av_csp_trc_function nits_to_pq = av_csp_trc_func_from_id(AVCOL_TRC_SMPTE2084);
	c.tone_source = float(nits_to_pq(source_peak));
	c.tone_target = float(nits_to_pq(output.hdr ? output.peak : output.sdr_white));

	mat3 gamut = gamut_matrix(from, to);
	for (size_t i = 0; i < gamut.size(); i++)
		c.gamut[i] = float(gamut[i]);
	return c;
}

mat3 gamut_matrix(AVColorPrimaries from, AVColorPrimaries to) {
	const AVColorPrimariesDesc* f = av_csp_primaries_desc_from_id(from);
	const AVColorPrimariesDesc* t = av_csp_primaries_desc_from_id(to);
	if (!f || !t || from == to)
		return identity_mat3;
	return multiply(inverse(rgb_to_xyz(*t)), multiply(bradford(f->wp, t->wp), rgb_to_xyz(*f)));
}

}
