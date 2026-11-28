#pragma once

#include "audio/convolver.hpp"
#include "audio/hrtf.hpp"
#include "audio/speaker_layout.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace tegu {

// A point on the unit sphere (x = front, y = left, z = up) with its quadrature weight (weights sum to 1)
struct sphere_node {
	double x;
	double y;
	double z;
	double weight;
};

// Lebedev 26-point octahedral quadrature on the unit sphere (Lebedev 1975), exact up to polynomial
// degree 7, so it integrates the products of the harmonics up to order 3 exactly. Detail of an HRTF
// set above order 3 still folds into the lower orders.
std::span<const sphere_node, 26> lebedev_26_nodes();

// Evaluates AmbiX (ACN ordering, SN3D normalization) real spherical harmonics Y_l^m(x, y, z) for
// orders 0..order (order in [0, 3]) into out[0 .. (order + 1)^2 - 1].
void ambix_spherical_harmonics(int order, double x, double y, double z, double* out);

// Renders ambisonic audio (orders 1..3, ACN or Furse-Malham ordering, SN3D, N3D or Furse-Malham
// normalization) to binaural stereo
// by decoding onto the 26 Lebedev virtual loudspeakers and folding their HRIRs into one spherical-
// harmonic filter per ambisonic channel. When extra_stereo is set (Opus channel mapping family 2),
// the trailing stereo pair bypasses the HRTF and sums sample-aligned as plain stereo.
class ambisonic_renderer {
public:
	static constexpr int max_supported_order = 3;

	ambisonic_renderer(const ambisonic_format& format, const hrtf_set& hrtf, int sample_rate);

	// From the responses at the virtual loudspeakers, in the order of lebedev_26_nodes()
	ambisonic_renderer(const ambisonic_format& format, std::span<const stereo_ir, 26> node_responses);

	size_t input_channels() const { return m_total_channels; }
	size_t latency() const { return m_convolver.latency(); }

	// Feeds interleaved input frames (ambisonic channels + optional extra stereo) and appends
	// interleaved stereo output frames to out.
	void process(const float* input, size_t frames, std::vector<float>& out);

	// Drains buffered input and convolution tail into out, then resets state
	void flush(std::vector<float>& out);

	void reset();

private:
	static std::vector<stereo_ir> node_responses(const hrtf_set& hrtf, int sample_rate);
	static std::vector<stereo_ir> build_filters(const ambisonic_format& format, std::span<const stereo_ir, 26> node_responses);

	ambisonic_format m_format;
	size_t m_decoded_channels = 0; // (min(order, 3) + 1)^2
	size_t m_total_channels = 0;   // (order + 1)^2 + (extra_stereo ? 2 : 0)
	size_t m_extra_offset = 0;     // channel index of extra stereo L
	partitioned_convolver m_convolver;
	std::vector<float> m_ambi_scratch;
	std::vector<float> m_extra_fifo; // head-locked stereo frames aligned with convolver latency
};

}
