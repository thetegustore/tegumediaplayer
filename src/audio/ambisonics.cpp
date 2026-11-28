#include "audio/ambisonics.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace tegu {

namespace {

constexpr double inv_sqrt2 = 0.70710678118654752440;
constexpr double inv_sqrt3 = 0.57735026918962576451;
constexpr double w_axis = 1.0 / 21.0;
constexpr double w_edge = 4.0 / 105.0;
constexpr double w_corner = 9.0 / 280.0;

// Lebedev (1975) 26-point degree-7 quadrature with exact octahedral O_h symmetry:
//   6 axis nodes, 12 edge-midpoint nodes, 8 cube-corner nodes.
// Sum of weights = 6/21 + 48/105 + 72/280 = 10/35 + 16/35 + 9/35 = 1.
constexpr std::array<sphere_node, 26> lebedev_26 = {{
	// 6 axis nodes
	{ 1.0,  0.0,  0.0, w_axis},
	{-1.0,  0.0,  0.0, w_axis},
	{ 0.0,  1.0,  0.0, w_axis},
	{ 0.0, -1.0,  0.0, w_axis},
	{ 0.0,  0.0,  1.0, w_axis},
	{ 0.0,  0.0, -1.0, w_axis},
	// 12 edge-midpoint nodes
	{ inv_sqrt2,  inv_sqrt2,  0.0, w_edge},
	{ inv_sqrt2, -inv_sqrt2,  0.0, w_edge},
	{-inv_sqrt2,  inv_sqrt2,  0.0, w_edge},
	{-inv_sqrt2, -inv_sqrt2,  0.0, w_edge},
	{ inv_sqrt2,  0.0,  inv_sqrt2, w_edge},
	{ inv_sqrt2,  0.0, -inv_sqrt2, w_edge},
	{-inv_sqrt2,  0.0,  inv_sqrt2, w_edge},
	{-inv_sqrt2,  0.0, -inv_sqrt2, w_edge},
	{ 0.0,  inv_sqrt2,  inv_sqrt2, w_edge},
	{ 0.0,  inv_sqrt2, -inv_sqrt2, w_edge},
	{ 0.0, -inv_sqrt2,  inv_sqrt2, w_edge},
	{ 0.0, -inv_sqrt2, -inv_sqrt2, w_edge},
	// 8 cube-corner nodes
	{ inv_sqrt3,  inv_sqrt3,  inv_sqrt3, w_corner},
	{ inv_sqrt3,  inv_sqrt3, -inv_sqrt3, w_corner},
	{ inv_sqrt3, -inv_sqrt3,  inv_sqrt3, w_corner},
	{ inv_sqrt3, -inv_sqrt3, -inv_sqrt3, w_corner},
	{-inv_sqrt3,  inv_sqrt3,  inv_sqrt3, w_corner},
	{-inv_sqrt3,  inv_sqrt3, -inv_sqrt3, w_corner},
	{-inv_sqrt3, -inv_sqrt3,  inv_sqrt3, w_corner},
	{-inv_sqrt3, -inv_sqrt3, -inv_sqrt3, w_corner},
}};

// The ACN index of the harmonic each Furse-Malham channel carries: W X Y Z, then R S T U V, then
// K L M N O P Q
constexpr size_t fuma_channel_acn[16] = {0, 3, 1, 2, 6, 7, 5, 8, 4, 12, 13, 11, 14, 10, 15, 9};

// The gain from Furse-Malham to SN3D of each harmonic by its ACN index. Furse-Malham takes W 3 dB
// down and scales every other harmonic so its largest value over the sphere is 1, so the gain is that
// largest value in SN3D.
const double fuma_to_sn3d[16] = {
	std::sqrt(2.0),                                                         // W
	1, 1, 1,                                                                // Y Z X
	std::sqrt(3.0) / 2, std::sqrt(3.0) / 2, 1, std::sqrt(3.0) / 2, std::sqrt(3.0) / 2, // V T R S U
	std::sqrt(5.0 / 8), std::sqrt(5.0) / 3, std::sqrt(32.0 / 45), 1, std::sqrt(32.0 / 45), std::sqrt(5.0) / 3, std::sqrt(5.0 / 8), // Q O M K L N P
};

int degree_of_acn(int n) {
	int l = 0;
	while ((l + 1) * (l + 1) <= n)
		l++;
	return l;
}

}

std::span<const sphere_node, 26> lebedev_26_nodes() {
	return lebedev_26;
}

void ambix_spherical_harmonics(int order, double x, double y, double z, double* out) {
	if (order < 0)
		return;
	// Order 0
	out[0] = 1.0;
	if (order < 1)
		return;

	// Order 1 (ACN: 1=Y, 2=Z, 3=X)
	out[1] = y;
	out[2] = z;
	out[3] = x;
	if (order < 2)
		return;

	// Order 2 (SN3D)
	const double sqrt3 = std::sqrt(3.0);
	out[4] = sqrt3 * x * y;
	out[5] = sqrt3 * y * z;
	out[6] = 0.5 * (3.0 * z * z - 1.0);
	out[7] = sqrt3 * x * z;
	out[8] = 0.5 * sqrt3 * (x * x - y * y);
	if (order < 3)
		return;

	// Order 3 (SN3D)
	const double sqrt5_8 = std::sqrt(5.0 / 8.0);
	const double sqrt15 = std::sqrt(15.0);
	const double sqrt3_8 = std::sqrt(3.0 / 8.0);
	out[9] = sqrt5_8 * y * (3.0 * x * x - y * y);
	out[10] = sqrt15 * x * y * z;
	out[11] = sqrt3_8 * y * (5.0 * z * z - 1.0);
	out[12] = 0.5 * z * (5.0 * z * z - 3.0);
	out[13] = sqrt3_8 * x * (5.0 * z * z - 1.0);
	out[14] = 0.5 * sqrt15 * z * (x * x - y * y);
	out[15] = sqrt5_8 * x * (x * x - 3.0 * y * y);
}

std::vector<stereo_ir> ambisonic_renderer::node_responses(const hrtf_set& hrtf, int sample_rate) {
	std::array<std::array<float, 3>, 26> points;
	for (size_t j = 0; j < lebedev_26.size(); j++)
		points[j] = {float(lebedev_26[j].x), float(lebedev_26[j].y), float(lebedev_26[j].z)};
	return hrtf.get_hrirs_cartesian(points, sample_rate);
}

std::vector<stereo_ir> ambisonic_renderer::build_filters(const ambisonic_format& format, std::span<const stereo_ir, 26> node_hrirs) {
	int order = std::clamp(format.order, 1, max_supported_order);
	size_t count = size_t((order + 1) * (order + 1));
	size_t max_len = 1;
	for (const stereo_ir& h : node_hrirs)
		max_len = std::max({max_len, h.left.size(), h.right.size()});

	// Combine the 26 virtual-speaker HRIRs into one binaural filter per spherical harmonic channel:
	//   H_n[t] = sum_j w_j * (2 * l(n) + 1) * Y_n(u_j) * h_j[t]
	std::vector<std::vector<double>> acc_l(count, std::vector<double>(max_len, 0.0));
	std::vector<std::vector<double>> acc_r(count, std::vector<double>(max_len, 0.0));

	double sh[16] = {};
	for (size_t j = 0; j < lebedev_26.size(); j++) {
		const sphere_node& node = lebedev_26[j];
		ambix_spherical_harmonics(order, node.x, node.y, node.z, sh);
		const auto& hl = node_hrirs[j].left;
		const auto& hr = node_hrirs[j].right;
		for (size_t n = 0; n < count; n++) {
			int l = degree_of_acn(int(n));
			double d = node.weight * double(2 * l + 1) * sh[n];
			for (size_t t = 0; t < hl.size(); t++)
				acc_l[n][t] += d * double(hl[t]);
			for (size_t t = 0; t < hr.size(); t++)
				acc_r[n][t] += d * double(hr[t]);
		}
	}

	// One filter for each input channel: the filter of the harmonic the channel carries, scaled from
	// the stream's normalization to SN3D
	std::vector<stereo_ir> filters(count);
	for (size_t c = 0; c < count; c++) {
		size_t n = format.ordering == TEGU_AMBISONIC_ORDER_FUMA ? fuma_channel_acn[c] : c;
		double scale = 1.0;
		if (format.normalization == TEGU_AMBISONIC_NORM_N3D)
			scale = 1.0 / std::sqrt(double(2 * degree_of_acn(int(n)) + 1));
		else if (format.normalization == TEGU_AMBISONIC_NORM_FUMA)
			scale = fuma_to_sn3d[n];
		filters[c].left.resize(max_len);
		filters[c].right.resize(max_len);
		for (size_t t = 0; t < max_len; t++) {
			filters[c].left[t] = float(acc_l[n][t] * scale);
			filters[c].right[t] = float(acc_r[n][t] * scale);
		}
	}
	return filters;
}

ambisonic_renderer::ambisonic_renderer(const ambisonic_format& format, const hrtf_set& hrtf, int sample_rate)
	: ambisonic_renderer(format, std::span<const stereo_ir, 26>(node_responses(hrtf, sample_rate).data(), 26)) {
}

ambisonic_renderer::ambisonic_renderer(const ambisonic_format& format, std::span<const stereo_ir, 26> node_responses)
	: m_format(format),
	  m_decoded_channels(size_t((std::clamp(format.order, 1, max_supported_order) + 1) * (std::clamp(format.order, 1, max_supported_order) + 1))),
	  m_total_channels(size_t(format.total_channels())),
	  m_extra_offset(size_t(format.ambisonic_channels())),
	  m_convolver(build_filters(format, node_responses)) {
}

void ambisonic_renderer::process(const float* input, size_t frames, std::vector<float>& out) {
	if (frames == 0 || m_total_channels == 0)
		return;

	size_t prev_out = out.size();
	if (m_total_channels == m_decoded_channels) {
		m_convolver.process(input, frames, out);
		return;
	}

	// Extract the ambisonic channels for convolution and buffer any extra head-locked stereo pair
	// sample-aligned with the convolver's output blocks.
	m_ambi_scratch.resize(frames * m_decoded_channels);
	for (size_t i = 0; i < frames; i++) {
		const float* frame = input + i * m_total_channels;
		float* dst = m_ambi_scratch.data() + i * m_decoded_channels;
		for (size_t c = 0; c < m_decoded_channels; c++)
			dst[c] = frame[c];
		if (m_format.extra_stereo) {
			m_extra_fifo.push_back(frame[m_extra_offset]);
			m_extra_fifo.push_back(frame[m_extra_offset + 1]);
		}
	}

	m_convolver.process(m_ambi_scratch.data(), frames, out);

	if (m_format.extra_stereo) {
		size_t emitted = out.size() - prev_out;
		size_t mix_samples = std::min(emitted, m_extra_fifo.size());
		for (size_t i = 0; i < mix_samples; i++)
			out[prev_out + i] += m_extra_fifo[i];
		if (mix_samples > 0)
			m_extra_fifo.erase(m_extra_fifo.begin(), m_extra_fifo.begin() + ptrdiff_t(mix_samples));
	}
}

void ambisonic_renderer::flush(std::vector<float>& out) {
	size_t prev_out = out.size();
	m_convolver.flush(out);
	if (m_format.extra_stereo && !m_extra_fifo.empty()) {
		size_t emitted = out.size() - prev_out;
		size_t mix_samples = std::min(emitted, m_extra_fifo.size());
		for (size_t i = 0; i < mix_samples; i++)
			out[prev_out + i] += m_extra_fifo[i];
		m_extra_fifo.clear();
	}
}

void ambisonic_renderer::reset() {
	m_convolver.reset();
	m_extra_fifo.clear();
}

}
