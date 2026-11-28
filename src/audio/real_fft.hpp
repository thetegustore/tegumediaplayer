#pragma once

#include <pffft/pffft.h>

#include <cstddef>
#include <vector>

namespace tegu {

// pffft takes buffers aligned to 16 bytes, which operator new gives
static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ >= 16);

// A real FFT of one size through pffft, with the spectrum in pffft's ordered layout: the DC and
// Nyquist bins' real parts first, then the real and imaginary part of each bin in between. The size
// is a power of two of at least 32.
class real_fft {
public:
	explicit real_fft(size_t size) : m_size(size), m_setup(pffft_new_setup(int(size), PFFFT_REAL)), m_work(size) {}
	~real_fft() { pffft_destroy_setup(m_setup); }
	real_fft(const real_fft&) = delete;
	real_fft& operator=(const real_fft&) = delete;

	size_t size() const { return m_size; }

	void forward(const float* in, float* out) { pffft_transform_ordered(m_setup, in, out, m_work.data(), PFFFT_FORWARD); }

	// Scaled, so it undoes forward()
	void backward(const float* in, float* out) {
		pffft_transform_ordered(m_setup, in, out, m_work.data(), PFFFT_BACKWARD);
		for (size_t i = 0; i < m_size; i++)
			out[i] /= float(m_size);
	}

private:
	size_t m_size;
	PFFFT_Setup* m_setup;
	std::vector<float> m_work;
};

}
