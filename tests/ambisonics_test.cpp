// Ambisonics binaural renderer: Lebedev 26-point quadrature exactness, the decoder's error for each
// order on a field of known order, the N3D and FuMa encodings, the bundled HRTF set, and extra
// head-locked stereo pass-through.

#include "audio/ambisonics.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace tegu;

namespace {

// The order of the harmonic with the ACN index
int degree(int acn) {
	int l = 0;
	while ((l + 1) * (l + 1) <= acn)
		l++;
	return l;
}

void lebedev_26_is_exact_for_orders_0_to_3() {
	auto nodes = lebedev_26_nodes();
	double w_sum = 0.0;
	for (const sphere_node& n : nodes)
		w_sum += n.weight;
	CHECK(std::fabs(w_sum - 1.0) < 1e-14);

	double gram[16][16] = {};
	double sh[16] = {};
	for (const sphere_node& node : nodes) {
		ambix_spherical_harmonics(3, node.x, node.y, node.z, sh);
		for (int a = 0; a < 16; a++) {
			for (int b = 0; b < 16; b++)
				gram[a][b] += node.weight * sh[a] * sh[b];
		}
	}

	double worst = 0.0;
	for (int a = 0; a < 16; a++) {
		for (int b = 0; b < 16; b++) {
			double expected = (a == b) ? 1.0 / double(2 * degree(a) + 1) : 0.0;
			worst = std::max(worst, std::fabs(gram[a][b] - expected));
		}
	}
	CHECK(worst < 1e-13);
	if (worst >= 1e-13)
		std::fprintf(stderr, "  Lebedev 26 orthogonality error %g\n", worst);
}

// Normalized L2 relative error between two equal-length stereo impulse responses
double relative_error(const std::vector<float>& rendered, const stereo_ir& target) {
	size_t n = std::min(rendered.size() / 2, target.left.size());
	double diff_sq = 0.0;
	double ref_sq = 0.0;
	for (size_t i = 0; i < n; i++) {
		double dl = double(rendered[i * 2]) - double(target.left[i]);
		double dr = double(rendered[i * 2 + 1]) - double(target.right[i]);
		diff_sq += dl * dl + dr * dr;
		ref_sq += double(target.left[i]) * double(target.left[i]) + double(target.right[i]) * double(target.right[i]);
	}
	return ref_sq > 0.0 ? std::sqrt(diff_sq / ref_sq) : 1.0;
}

// Computes the exact degree-N spherical harmonic projection of the HRTF set at direction (x, y, z)
stereo_ir sh_projected_hrir(int order, double x, double y, double z, const hrtf_set& hrtf) {
	auto nodes = lebedev_26_nodes();
	double src_sh[16] = {};
	ambix_spherical_harmonics(order, x, y, z, src_sh);
	int count = (order + 1) * (order + 1);

	stereo_ir proj;
	double node_sh[16] = {};
	for (size_t j = 0; j < nodes.size(); j++) {
		const sphere_node& node = nodes[j];
		ambix_spherical_harmonics(order, node.x, node.y, node.z, node_sh);
		double gain = 0.0;
		for (int n = 0; n < count; n++)
			gain += node.weight * double(2 * degree(n) + 1) * node_sh[n] * src_sh[n];
		stereo_ir h = hrtf.get_hrir_cartesian(float(node.x), float(node.y), float(node.z), 48000);
		if (proj.left.size() < h.left.size()) {
			proj.left.resize(h.left.size(), 0.0f);
			proj.right.resize(h.right.size(), 0.0f);
		}
		for (size_t i = 0; i < h.left.size(); i++) {
			proj.left[i] += float(gain * double(h.left[i]));
			proj.right[i] += float(gain * double(h.right[i]));
		}
	}
	return proj;
}

// The directions the tests put sources at, as azimuth and elevation in degrees
struct test_direction {
	const char* name;
	double azimuth;
	double elevation;
	int louder_ear; // 0 for left, 1 for right, -1 for neither
};
constexpr test_direction directions[] = {
	{"front", 0, 0, -1},
	{"left", 90, 0, 0},
	{"right", -90, 0, 1},
	{"back", 180, 0, -1},
	{"elevated left", 45, 35, 0},
	{"low right back", -120, -50, 1},
};

std::array<double, 3> unit_vector(const test_direction& d) {
	double az = d.azimuth * std::numbers::pi / 180, el = d.elevation * std::numbers::pi / 180;
	return {std::cos(el) * std::cos(az), std::cos(el) * std::sin(az), std::sin(el)};
}

// The stereo output of the renderer for one sample of the input frame, with its tail
std::vector<float> render_impulse(ambisonic_renderer& renderer, const std::vector<float>& frame) {
	std::vector<float> out;
	renderer.process(frame.data(), 1, out);
	renderer.flush(out);
	return out;
}

// An AmbiX encoding, ACN with SN3D, of a source at the direction, as one input frame
std::vector<float> encode(int order, const std::array<double, 3>& u) {
	double sh[16] = {};
	ambix_spherical_harmonics(order, u[0], u[1], u[2], sh);
	std::vector<float> frame(size_t((order + 1) * (order + 1)));
	for (size_t n = 0; n < frame.size(); n++)
		frame[n] = float(sh[n]);
	return frame;
}

// A sound field whose spherical harmonic coefficients up to order 3 are each a filter of its own: the
// response at a direction is the sum of the coefficients' filters weighted by the harmonics there.
// A field of known order has a known error at each decoder order, which a measured HRTF set doesn't.
struct order_3_field {
	static constexpr size_t taps = 32;
	std::array<stereo_ir, 16> coefficients;

	order_3_field() {
		std::mt19937 random(11);
		std::uniform_real_distribution<float> tap(-0.5f, 0.5f);
		for (stereo_ir& c : coefficients) {
			c.left.resize(taps);
			c.right.resize(taps);
			for (size_t t = 0; t < taps; t++) {
				c.left[t] = tap(random);
				c.right[t] = tap(random);
			}
		}
	}

	// The response at the direction from the coefficients of orders up to the order
	stereo_ir response(const std::array<double, 3>& u, int order) const {
		double sh[16] = {};
		ambix_spherical_harmonics(3, u[0], u[1], u[2], sh);
		stereo_ir r{std::vector<float>(taps, 0.0f), std::vector<float>(taps, 0.0f)};
		for (int n = 0; n < (order + 1) * (order + 1); n++) {
			for (size_t t = 0; t < taps; t++) {
				r.left[t] += float(sh[n]) * coefficients[size_t(n)].left[t];
				r.right[t] += float(sh[n]) * coefficients[size_t(n)].right[t];
			}
		}
		return r;
	}

	std::array<stereo_ir, 26> node_responses() const {
		std::array<stereo_ir, 26> nodes;
		auto lebedev = lebedev_26_nodes();
		for (size_t j = 0; j < 26; j++)
			nodes[j] = response({lebedev[j].x, lebedev[j].y, lebedev[j].z}, 3);
		return nodes;
	}
};

// The largest difference between the stereo output and the response
float difference(const std::vector<float>& rendered, const stereo_ir& expected) {
	float worst = 0;
	for (size_t i = 0; i < rendered.size() / 2; i++) {
		float l = i < expected.left.size() ? expected.left[i] : 0.0f;
		float r = i < expected.right.size() ? expected.right[i] : 0.0f;
		worst = std::max({worst, std::fabs(rendered[i * 2] - l), std::fabs(rendered[i * 2 + 1] - r)});
	}
	return worst;
}

// A source at a known direction comes out as that direction's response within the decoder's error for
// its order. For a field of order 3, that error is exactly the field's part above the decoder's order,
// since the 26-point Lebedev grid integrates the products of the harmonics of orders up to 3 exactly.
// So order 3 gives the whole response, and orders 1 and 2 give the field's orders up to theirs.
void a_source_comes_out_as_its_response_within_the_decoders_error() {
	order_3_field field;
	std::array<stereo_ir, 26> nodes = field.node_responses();
	for (int order = 1; order <= 3; order++) {
		ambisonic_renderer renderer({order, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false}, nodes);
		for (const test_direction& d : directions) {
			std::array<double, 3> u = unit_vector(d);
			std::vector<float> out = render_impulse(renderer, encode(order, u));
			float off = difference(out, field.response(u, order));
			CHECK(off < 1e-5f);
			if (off >= 1e-5f)
				std::fprintf(stderr, "  %s, order %d: off by %g\n", d.name, order, double(off));
		}
	}
}

// The largest value over the sphere of each SN3D harmonic up to order 3, found over a dense
// Fibonacci lattice, which is what Furse-Malham scales each harmonic but W to
std::array<double, 16> sn3d_maxima() {
	std::array<double, 16> maxima{};
	constexpr int points = 1000000;
	double sh[16] = {};
	for (int i = 0; i < points; i++) {
		double z = 1 - 2 * (i + 0.5) / points;
		double ring = std::sqrt(1 - z * z);
		double angle = std::numbers::pi * (3 - std::sqrt(5.0)) * i;
		ambix_spherical_harmonics(3, ring * std::cos(angle), ring * std::sin(angle), z, sh);
		for (int n = 0; n < 16; n++)
			maxima[size_t(n)] = std::max(maxima[size_t(n)], std::fabs(sh[n]));
	}
	return maxima;
}

// A Furse-Malham frame from an AmbiX one, by the format's definition: the channels in the order
// W X Y Z, R S T U V, K L M N O P Q, W 3 dB down, and every other harmonic divided by its largest
// value over the sphere
std::vector<float> fuma_encode(const std::vector<float>& acn) {
	static const std::array<double, 16> maxima = sn3d_maxima();
	// The ACN index of each Furse-Malham channel's harmonic, from the letters' degree and order:
	// X is 1,1 and Y is 1,-1, R S T U V are 2,0 2,1 2,-1 2,2 2,-2, and K L M N O P Q are 3,0 3,1
	// 3,-1 3,2 3,-2 3,3 3,-3. ACN puts degree l and order m at l*l + l + m.
	const int degrees_orders[16][2] = {{0, 0}, {1, 1}, {1, -1}, {1, 0}, {2, 0}, {2, 1}, {2, -1}, {2, 2}, {2, -2}, {3, 0}, {3, 1}, {3, -1}, {3, 2}, {3, -2}, {3, 3}, {3, -3}};
	std::vector<float> fuma(acn.size());
	for (size_t c = 0; c < acn.size(); c++) {
		int l = degrees_orders[c][0], m = degrees_orders[c][1];
		size_t n = size_t(l * l + l + m);
		fuma[c] = float(c == 0 ? acn[n] / std::numbers::sqrt2 : acn[n] / maxima[n]);
	}
	return fuma;
}

// N3D, and Furse-Malham up to third order, encodings of the same source render as AmbiX does
void other_encodings_render_as_ambix_does() {
	order_3_field field;
	std::array<stereo_ir, 26> nodes = field.node_responses();
	for (const test_direction& d : directions) {
		std::array<double, 3> u = unit_vector(d);
		for (int order = 1; order <= 3; order++) {
			ambisonic_renderer ambix({order, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false}, nodes);
			ambisonic_renderer n3d({order, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_N3D, false}, nodes);
			std::vector<float> sn3d_frame = encode(order, u);
			std::vector<float> n3d_frame = sn3d_frame;
			for (size_t n = 0; n < n3d_frame.size(); n++)
				n3d_frame[n] *= float(std::sqrt(2.0 * degree(int(n)) + 1));
			std::vector<float> expected = render_impulse(ambix, sn3d_frame);
			std::vector<float> got = render_impulse(n3d, n3d_frame);
			float worst = 0;
			for (size_t i = 0; i < expected.size(); i++)
				worst = std::max(worst, std::fabs(expected[i] - got[i]));
			CHECK(got.size() == expected.size() && worst < 1e-5f);
		}

		// Furse-Malham up to its third order
		for (int order = 1; order <= 3; order++) {
			ambisonic_renderer ambix({order, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false}, nodes);
			ambisonic_renderer fuma({order, TEGU_AMBISONIC_ORDER_FUMA, TEGU_AMBISONIC_NORM_FUMA, false}, nodes);
			std::vector<float> acn = encode(order, u);
			std::vector<float> fuma_frame = fuma_encode(acn);
			std::vector<float> expected = render_impulse(ambix, acn);
			std::vector<float> got = render_impulse(fuma, fuma_frame);
			float worst = 0;
			for (size_t i = 0; i < expected.size(); i++)
				worst = std::max(worst, std::fabs(expected[i] - got[i]));
			CHECK(got.size() == expected.size() && worst < 1e-5f);
			if (worst >= 1e-5f)
				std::fprintf(stderr, "  %s, Furse-Malham order %d: off by %g\n", d.name, order, double(worst));
		}
	}
}

// With the bundled HRTF set, a source renders as the set's order-N projection, and the ear nearer the
// source is the louder one
void the_bundled_set_renders_as_its_projection() {
	std::string error;
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	CHECK(hrtf != nullptr);
	if (!hrtf)
		return;

	for (const test_direction& d : directions) {
		std::array<double, 3> u = unit_vector(d);
		for (int order = 1; order <= 3; order++) {
			ambisonic_renderer renderer({order, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false}, *hrtf, 48000);
			std::vector<float> out = render_impulse(renderer, encode(order, u));
			CHECK(relative_error(out, sh_projected_hrir(order, u[0], u[1], u[2], *hrtf)) < 1e-4);

			double energy_l = 0, energy_r = 0;
			for (size_t i = 0; i < out.size(); i += 2) {
				energy_l += double(out[i]) * double(out[i]);
				energy_r += double(out[i + 1]) * double(out[i + 1]);
			}
			if (d.louder_ear == 0)
				CHECK(energy_l > energy_r);
			else if (d.louder_ear == 1)
				CHECK(energy_r > energy_l);
		}
	}
}

void extra_stereo_plays_as_plain_stereo_beside_ambisonics() {
	std::string error;
	std::unique_ptr<hrtf_set> hrtf = hrtf_set::load_default(error);
	CHECK(hrtf != nullptr);
	if (!hrtf)
		return;

	ambisonic_format fmt_plain{1, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false};
	ambisonic_format fmt_extra{1, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, true};

	constexpr size_t frames = 600; // crosses multiple convolver blocks + partial tail
	std::vector<float> ambi_only(frames * 4, 0.0f);
	std::vector<float> extra_only(frames * 6, 0.0f);
	std::vector<float> combined(frames * 6, 0.0f);
	std::vector<float> expected_extra(frames * 2, 0.0f);

	for (size_t i = 0; i < frames; i++) {
		double t = double(i) / 48000.0;
		float s_ambi = float(0.3 * std::sin(2.0 * std::numbers::pi * 440.0 * t));
		float ex_l = float(0.4 * std::sin(2.0 * std::numbers::pi * 1000.0 * t));
		float ex_r = float(0.25 * std::cos(2.0 * std::numbers::pi * 2000.0 * t));

		// Front source in AmbiX: W = 1, X = 1 (ACN 0 and 3)
		ambi_only[i * 4 + 0] = s_ambi;
		ambi_only[i * 4 + 3] = s_ambi;

		extra_only[i * 6 + 4] = ex_l;
		extra_only[i * 6 + 5] = ex_r;

		combined[i * 6 + 0] = s_ambi;
		combined[i * 6 + 3] = s_ambi;
		combined[i * 6 + 4] = ex_l;
		combined[i * 6 + 5] = ex_r;

		expected_extra[i * 2 + 0] = ex_l;
		expected_extra[i * 2 + 1] = ex_r;
	}

	auto run = [&](ambisonic_renderer& r, const std::vector<float>& in) {
		std::vector<float> out;
		size_t ch = r.input_channels();
		size_t total = in.size() / ch;
		size_t pos = 0;
		while (pos < total) {
			size_t n = std::min<size_t>(113, total - pos);
			r.process(in.data() + pos * ch, n, out);
			pos += n;
		}
		r.flush(out);
		return out;
	};

	ambisonic_renderer r_plain(fmt_plain, *hrtf, 48000);
	ambisonic_renderer r_extra_only(fmt_extra, *hrtf, 48000);
	ambisonic_renderer r_combined(fmt_extra, *hrtf, 48000);

	std::vector<float> out_ambi = run(r_plain, ambi_only);
	std::vector<float> out_extra = run(r_extra_only, extra_only);
	std::vector<float> out_combined = run(r_combined, combined);

	CHECK(out_extra.size() == out_ambi.size());
	CHECK(out_combined.size() == out_ambi.size());
	CHECK(out_extra.size() >= expected_extra.size());

	// Extra stereo alone comes out bit-for-bit as plain stereo (zero HRTF coloration or crosstalk)
	float extra_err = 0.0f;
	for (size_t i = 0; i < expected_extra.size(); i++)
		extra_err = std::max(extra_err, std::fabs(out_extra[i] - expected_extra[i]));
	CHECK(extra_err < 1e-6f);

	// Combined output equals rendered ambisonics + plain stereo
	float sum_err = 0.0f;
	for (size_t i = 0; i < out_ambi.size(); i++) {
		float exp = out_ambi[i] + (i < expected_extra.size() ? expected_extra[i] : 0.0f);
		sum_err = std::max(sum_err, std::fabs(out_combined[i] - exp));
	}
	CHECK(sum_err < 1e-5f);
}

}

int main() {
	const test::test_case tests[] = {
		{"lebedev_26_is_exact_for_orders_0_to_3", lebedev_26_is_exact_for_orders_0_to_3},
		{"a_source_comes_out_as_its_response_within_the_decoders_error", a_source_comes_out_as_its_response_within_the_decoders_error},
		{"other_encodings_render_as_ambix_does", other_encodings_render_as_ambix_does},
		{"the_bundled_set_renders_as_its_projection", the_bundled_set_renders_as_its_projection},
		{"extra_stereo_plays_as_plain_stereo_beside_ambisonics", extra_stereo_plays_as_plain_stereo_beside_ambisonics},
	};
	return test::run_tests(tests);
}
