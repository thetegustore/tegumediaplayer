#include "audio/convolver.hpp"

#include <immintrin.h>
#include <pffft/pffft.h>

#include <algorithm>
#include <cstring>

namespace tegu {

void partitioned_convolver::aligned_deleter::operator()(float* p) const noexcept {
	if (p)
		pffft_aligned_free(p);
}

partitioned_convolver::aligned_buffer partitioned_convolver::alloc_aligned(size_t count) {
	if (count == 0)
		return {};
	auto* p = static_cast<float*>(pffft_aligned_malloc(count * sizeof(float)));
	if (p)
		std::memset(p, 0, count * sizeof(float));
	return aligned_buffer(p);
}

partitioned_convolver::partitioned_convolver(std::span<const stereo_ir> filters)
	: m_channels(filters.size()) {
	for (const stereo_ir& f : filters)
		m_filter_length = std::max({m_filter_length, f.left.size(), f.right.size()});
	if (m_channels == 0)
		return;
	if (m_filter_length == 0)
		m_filter_length = 1;

	m_partitions = (m_filter_length + block_size - 1) / block_size;
	m_setup = pffft_new_setup(int(fft_size), PFFFT_REAL);

	size_t total_slots = m_partitions * m_channels;
	m_filters = alloc_aligned(total_slots * 2 * slot_stride);
	m_fdl = alloc_aligned(total_slots * slot_stride);
	m_in_buf = alloc_aligned(m_channels * slot_stride);
	m_work = alloc_aligned(fft_size);
	m_acc_l = alloc_aligned(fft_size);
	m_acc_r = alloc_aligned(fft_size);
	m_time_l = alloc_aligned(fft_size);
	m_time_r = alloc_aligned(fft_size);
	m_overlap_l = alloc_aligned(block_size);
	m_overlap_r = alloc_aligned(block_size);

	m_channel_active.assign(m_channels, 0);
	m_part_active_l.assign(m_partitions * m_channels, 0);
	m_part_active_r.assign(m_partitions * m_channels, 0);

	// Transform each partition of each channel's left and right impulse response into unordered
	// PFFFT_REAL spectra ready for pffft_zconvolve_accumulate
	aligned_buffer fft_tmp = alloc_aligned(fft_size);
	auto transform_ir = [&](const std::vector<float>& ir, size_t ch, bool left) {
		for (size_t p = 0; p < m_partitions; p++) {
			std::memset(fft_tmp.get(), 0, fft_size * sizeof(float));
			size_t start = p * block_size;
			bool part_active = false;
			if (start < ir.size()) {
				size_t n = std::min(block_size, ir.size() - start);
				for (size_t i = 0; i < n; i++) {
					float v = ir[start + i];
					fft_tmp[i] = v;
					if (v != 0.0f)
						part_active = true;
				}
			}
			if (part_active) {
				m_channel_active[ch] = 1;
				(left ? m_part_active_l : m_part_active_r)[p * m_channels + ch] = 1;
				float* dst = left ? filter_l(p, ch) : filter_r(p, ch);
				pffft_transform(m_setup, fft_tmp.get(), dst, m_work.get(), PFFFT_FORWARD);
			}
		}
	};

	for (size_t c = 0; c < m_channels; c++) {
		transform_ir(filters[c].left, c, true);
		transform_ir(filters[c].right, c, false);
	}
}

partitioned_convolver::~partitioned_convolver() {
	if (m_setup)
		pffft_destroy_setup(m_setup);
}

void partitioned_convolver::process_block(float* stereo_out) {
	constexpr float inv_n = 1.0f / float(fft_size);

	// Forward FFT directly from each channel's aligned zero-padded input slot
	for (size_t c = 0; c < m_channels; c++) {
		if (!m_channel_active[c])
			continue;
		pffft_transform(m_setup, in_slot(c), fdl_slot(m_fdl_pos, c), m_work.get(), PFFFT_FORWARD);
	}

	bool any_l = false;
	bool any_r = false;
	for (size_t p = 0; p < m_partitions; p++) {
		size_t slot = (m_fdl_pos + m_partitions - p) % m_partitions;
		size_t base = p * m_channels;
		for (size_t c = 0; c < m_channels; c++) {
			uint8_t active_l = m_part_active_l[base + c];
			uint8_t active_r = m_part_active_r[base + c];
			if (!active_l && !active_r)
				continue;
			const float* x = fdl_slot(slot, c);
			if (active_l) {
				if (!any_l) {
					pffft_zconvolve_scale(m_setup, x, filter_l(p, c), m_acc_l.get(), inv_n);
					any_l = true;
				} else {
					pffft_zconvolve_accumulate(m_setup, x, filter_l(p, c), m_acc_l.get(), inv_n);
				}
			}
			if (active_r) {
				if (!any_r) {
					pffft_zconvolve_scale(m_setup, x, filter_r(p, c), m_acc_r.get(), inv_n);
					any_r = true;
				} else {
					pffft_zconvolve_accumulate(m_setup, x, filter_r(p, c), m_acc_r.get(), inv_n);
				}
			}
		}
	}

	if (any_l)
		pffft_transform(m_setup, m_acc_l.get(), m_time_l.get(), m_work.get(), PFFFT_BACKWARD);
	else
		std::memset(m_time_l.get(), 0, fft_size * sizeof(float));

	if (any_r)
		pffft_transform(m_setup, m_acc_r.get(), m_time_r.get(), m_work.get(), PFFFT_BACKWARD);
	else
		std::memset(m_time_r.get(), 0, fft_size * sizeof(float));

	// Vectorized overlap-add and stereo interleaving, 4 stereo frames (8 floats) per step
	const float* tl = m_time_l.get();
	const float* tr = m_time_r.get();
	float* ol = m_overlap_l.get();
	float* or_ = m_overlap_r.get();
	for (size_t i = 0; i < block_size; i += 4) {
		__m128 l = _mm_add_ps(_mm_load_ps(tl + i), _mm_load_ps(ol + i));
		__m128 r = _mm_add_ps(_mm_load_ps(tr + i), _mm_load_ps(or_ + i));
		_mm_storeu_ps(stereo_out + i * 2, _mm_unpacklo_ps(l, r));
		_mm_storeu_ps(stereo_out + i * 2 + 4, _mm_unpackhi_ps(l, r));
	}
	std::memcpy(ol, tl + block_size, block_size * sizeof(float));
	std::memcpy(or_, tr + block_size, block_size * sizeof(float));

	m_fdl_pos = (m_fdl_pos + 1) % m_partitions;
}

void partitioned_convolver::process(const float* input, size_t frames, std::vector<float>& out) {
	if (m_channels == 0 || frames == 0)
		return;
	m_has_input = true;

	size_t offset = 0;
	const size_t ch = m_channels;
	while (offset < frames) {
		size_t take = std::min(block_size - m_in_pos, frames - offset);
		const float* src = input + offset * ch;
		for (size_t i = 0; i < take; i++) {
			const float* frame = src + i * ch;
			size_t pos = m_in_pos + i;
			for (size_t c = 0; c < ch; c++)
				m_in_buf[c * slot_stride + pos] = frame[c];
		}
		m_in_pos += take;
		offset += take;

		if (m_in_pos == block_size) {
			size_t prev = out.size();
			out.resize(prev + block_size * 2);
			process_block(out.data() + prev);
			m_in_pos = 0;
		}
	}
}

void partitioned_convolver::flush(std::vector<float>& out) {
	if (m_channels == 0 || !m_has_input)
		return;

	size_t tail = m_in_pos + (m_filter_length > 1 ? m_filter_length - 1 : 0);
	if (tail == 0) {
		reset();
		return;
	}

	size_t start_out = out.size();
	size_t produced = 0;
	while (produced < tail) {
		// Zero-pad the unused tail of the current input block
		for (size_t c = 0; c < m_channels; c++)
			std::memset(in_slot(c) + m_in_pos, 0, (block_size - m_in_pos) * sizeof(float));
		size_t prev = out.size();
		out.resize(prev + block_size * 2);
		process_block(out.data() + prev);
		m_in_pos = 0;
		produced += block_size;
	}
	out.resize(start_out + tail * 2);
	reset();
}

void partitioned_convolver::reset() {
	if (m_channels == 0)
		return;
	std::memset(m_fdl.get(), 0, m_partitions * m_channels * slot_stride * sizeof(float));
	std::memset(m_in_buf.get(), 0, m_channels * slot_stride * sizeof(float));
	std::memset(m_overlap_l.get(), 0, block_size * sizeof(float));
	std::memset(m_overlap_r.get(), 0, block_size * sizeof(float));
	m_in_pos = 0;
	m_fdl_pos = 0;
	m_has_input = false;
}

}
