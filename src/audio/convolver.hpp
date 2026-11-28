#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

struct PFFFT_Setup;

namespace tegu {

// A pair of left and right impulse responses for one input channel
struct stereo_ir {
	std::vector<float> left;
	std::vector<float> right;
};

// Uniformly partitioned overlap-add FFT convolver from N input channels to stereo (2 channels).
// Each block runs N forward real FFTs, frequency-domain complex multiply-accumulate across
// partitions, and only 2 inverse real FFTs.
class partitioned_convolver {
public:
	static constexpr size_t block_size = 512;
	static constexpr size_t fft_size = block_size * 2;
	// +16 floats (64 bytes) avoids 4 KiB L1d cache-set aliasing across channels while staying 64-byte aligned
	static constexpr size_t slot_stride = fft_size + 16;

	explicit partitioned_convolver(std::span<const stereo_ir> filters);
	~partitioned_convolver();

	partitioned_convolver(const partitioned_convolver&) = delete;
	partitioned_convolver& operator=(const partitioned_convolver&) = delete;

	size_t input_channels() const { return m_channels; }
	size_t filter_length() const { return m_filter_length; }
	size_t partitions() const { return m_partitions; }

	// Input frames currently buffered waiting for the next block boundary (0 .. block_size - 1)
	size_t latency() const { return m_in_pos; }

	// Feeds interleaved input frames and appends any completed interleaved stereo frames to out
	void process(const float* input, size_t frames, std::vector<float>& out);

	// Drains buffered input and the convolution tail into out, then resets state
	void flush(std::vector<float>& out);

	// Clears buffered input, overlap, and frequency-domain delay line
	void reset();

private:
	struct aligned_deleter {
		void operator()(float* p) const noexcept;
	};
	using aligned_buffer = std::unique_ptr<float[], aligned_deleter>;

	static aligned_buffer alloc_aligned(size_t count);

	void process_block(float* stereo_out);

	float* filter_l(size_t partition, size_t channel) { return m_filters.get() + ((partition * m_channels + channel) * 2) * slot_stride; }
	float* filter_r(size_t partition, size_t channel) { return m_filters.get() + ((partition * m_channels + channel) * 2 + 1) * slot_stride; }
	const float* filter_l(size_t partition, size_t channel) const { return m_filters.get() + ((partition * m_channels + channel) * 2) * slot_stride; }
	const float* filter_r(size_t partition, size_t channel) const { return m_filters.get() + ((partition * m_channels + channel) * 2 + 1) * slot_stride; }
	float* fdl_slot(size_t slot, size_t channel) { return m_fdl.get() + (slot * m_channels + channel) * slot_stride; }
	float* in_slot(size_t channel) { return m_in_buf.get() + channel * slot_stride; }

	PFFFT_Setup* m_setup = nullptr;
	size_t m_channels = 0;
	size_t m_filter_length = 0;
	size_t m_partitions = 0;

	aligned_buffer m_filters;   // [partitions][channels][2 (L, R)][slot_stride]
	std::vector<uint8_t> m_channel_active; // 1 when a channel has any non-zero filter taps
	std::vector<uint8_t> m_part_active_l;  // [partitions * channels] 1 when partition L is non-zero
	std::vector<uint8_t> m_part_active_r;  // [partitions * channels] 1 when partition R is non-zero
	aligned_buffer m_fdl;       // [partitions][channels][slot_stride]
	aligned_buffer m_in_buf;    // [channels][slot_stride], second half permanently zero for direct FFT
	aligned_buffer m_work;      // [fft_size]
	aligned_buffer m_acc_l;     // [fft_size]
	aligned_buffer m_acc_r;     // [fft_size]
	aligned_buffer m_time_l;    // [fft_size]
	aligned_buffer m_time_r;    // [fft_size]
	aligned_buffer m_overlap_l; // [block_size]
	aligned_buffer m_overlap_r; // [block_size]

	size_t m_in_pos = 0;
	size_t m_fdl_pos = 0;
	bool m_has_input = false;
};

}
