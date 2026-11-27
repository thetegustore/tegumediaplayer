#include "video/display_color.hpp"

namespace tegu {

namespace {

constexpr double default_hdr_peak = 1000;

// XYZ of a chromaticity at luminance 1
vec3 xyz(const h273::xy& c) {
	return {c.x / c.y, 1, (1 - c.x - c.y) / c.y};
}

// Linear RGB to XYZ, by SMPTE RP 177
mat3 rgb_to_xyz(const h273::primaries_xy& d) {
	vec3 r = xyz(d.red), g = xyz(d.green), b = xyz(d.blue);
	mat3 m = {r[0], g[0], b[0], r[1], g[1], b[1], r[2], g[2], b[2]};
	return multiply(m, diagonal(multiply(inverse(m), xyz(d.white))));
}

// XYZ under one white point to XYZ under another
mat3 bradford(const h273::xy& from, const h273::xy& to) {
	constexpr mat3 cone = {0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296};
	vec3 f = multiply(cone, xyz(from));
	vec3 t = multiply(cone, xyz(to));
	return multiply(inverse(cone), multiply(diagonal({t[0] / f[0], t[1] / f[1], t[2] / f[2]}), cone));
}

double pq_peak(const color_description& source) {
	return source.peak > 0 ? source.peak : default_hdr_peak;
}

}

color_description describe_color(const video_color& color) {
	color_description d;
	d.transfer = color.transfer;
	d.primaries = color.primaries;
	d.peak = color.max_content_light > 0 ? color.max_content_light : color.mastering_luminance;
	return d;
}

color_conversion plan_conversion(const color_description& source, const display_output& output) {
	h273::primaries from = source.primaries;
	if (!h273::chromaticities(from))
		from = h273::is_hdr(source.transfer) ? h273::primaries::bt2020 : h273::primaries::bt709;
	h273::primaries to = output.hdr ? h273::primaries::bt2020 : h273::primaries::bt709;

	color_conversion c;
	double source_peak = output.sdr_white;
	if (source.transfer == h273::transfer::pq) {
		c.transfer = color_conversion::pq;
		source_peak = pq_peak(source);
	} else if (source.transfer == h273::transfer::hlg) {
		// HLG is display-referred, so on an HDR display it is shown for that display's peak
		c.transfer = color_conversion::hlg;
		c.hlg_peak = float(output.hdr ? output.peak : default_hdr_peak);
		source_peak = c.hlg_peak;
	} else {
		c.transfer = from == to && !output.hdr ? color_conversion::as_is : color_conversion::gamma;
	}

	// Brightness scales HDR video shown in HDR, and its peak with it, so tone mapping still keeps it
	// within the display's peak
	if (output.hdr && h273::is_hdr(source.transfer)) {
		c.brightness = float(output.hdr_brightness);
		source_peak *= output.hdr_brightness;
	}
	c.tone_source = float(h273::nits_to_pq(source_peak));
	c.tone_target = float(h273::nits_to_pq(output.hdr ? output.peak : output.sdr_white));

	mat3 gamut = gamut_matrix(from, to);
	for (size_t i = 0; i < gamut.size(); i++)
		c.gamut[i] = float(gamut[i]);
	return c;
}

mat3 gamut_matrix(h273::primaries from, h273::primaries to) {
	std::optional<h273::primaries_xy> f = h273::chromaticities(from);
	std::optional<h273::primaries_xy> t = h273::chromaticities(to);
	if (!f || !t || from == to)
		return identity_mat3;
	return multiply(inverse(rgb_to_xyz(*t)), multiply(bradford(f->white, t->white), rgb_to_xyz(*f)));
}

}
