#pragma once

#include <cmath>
#include <numbers>

namespace tegu {

// A second-order IIR filter in direct form II transposed, in double precision so low-frequency
// cutoffs stay accurate at high sample rates
class biquad {
public:
	static constexpr double butterworth_q = std::numbers::sqrt2 / 2;

	// Second-order low-pass, high-pass and all-pass sections via the bilinear transform
	static biquad lowpass(double cutoff_hz, double sample_rate, double q = butterworth_q) {
		double k = std::tan(std::numbers::pi * cutoff_hz / sample_rate);
		double k2 = k * k;
		double norm = 1.0 / (1.0 + k / q + k2);
		double b0 = k2 * norm;
		return {b0, 2.0 * b0, b0, 2.0 * (k2 - 1.0) * norm, (1.0 - k / q + k2) * norm};
	}

	static biquad highpass(double cutoff_hz, double sample_rate, double q = butterworth_q) {
		double k = std::tan(std::numbers::pi * cutoff_hz / sample_rate);
		double k2 = k * k;
		double norm = 1.0 / (1.0 + k / q + k2);
		return {norm, -2.0 * norm, norm, 2.0 * (k2 - 1.0) * norm, (1.0 - k / q + k2) * norm};
	}

	// Matches the phase of two cascaded low-pass and high-pass sections of the same cutoff and Q
	// summed together, with unity magnitude at every frequency
	static biquad allpass(double cutoff_hz, double sample_rate, double q = butterworth_q) {
		double k = std::tan(std::numbers::pi * cutoff_hz / sample_rate);
		double k2 = k * k;
		double norm = 1.0 / (1.0 + k / q + k2);
		double a1 = 2.0 * (k2 - 1.0) * norm;
		double a2 = (1.0 - k / q + k2) * norm;
		return {a2, a1, 1.0, a1, a2};
	}

	biquad() = default;

	double process(double x) {
		double y = m_b0 * x + m_z1;
		m_z1 = m_b1 * x - m_a1 * y + m_z2;
		m_z2 = m_b2 * x - m_a2 * y;
		return y;
	}

	void reset() {
		m_z1 = 0;
		m_z2 = 0;
	}

private:
	biquad(double b0, double b1, double b2, double a1, double a2)
		: m_b0(b0), m_b1(b1), m_b2(b2), m_a1(a1), m_a2(a2) {}

	double m_b0 = 1, m_b1 = 0, m_b2 = 0;
	double m_a1 = 0, m_a2 = 0;
	double m_z1 = 0, m_z2 = 0;
};

}
