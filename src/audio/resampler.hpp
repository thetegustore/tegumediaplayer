#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tegu {

// How the resampler finds the samples between the input's
enum class resampler_kind {
	sinc,    // Julius O. Smith's bandlimited interpolation with a Kaiser-windowed sinc
	cubic,   // Olli Niemitalo's 4-point third-order Hermite interpolator
	linear,
	nearest,
};

// Converts interleaved 32-bit float audio from one sample rate to another. The ratio of input frames
// to output frames, which includes the playing speed, may change between any two output frames.
//
// Output frame n plays the input at a position that moves on by the ratio from one output frame to
// the next, so the output is in time with the input. The resampler holds back the input its filter
// still needs past the next output's position, which latency() tells. The sinc filter lowers its
// cutoff along with the ratio when the output's rate is lower, so frequencies above the output's
// Nyquist rate don't fold back. The other kinds don't, and alias.
class resampler {
public:
	// For each zero_crossings on each side of the sinc's center, at the input's rate, when the
	// output's rate isn't lower. The other kinds ignore it.
	static constexpr int min_zero_crossings = 4;
	static constexpr int max_zero_crossings = 64;
	static constexpr int default_zero_crossings = 24; // the shortest no worse than swresample's default filter

	resampler(resampler_kind kind, int channels, int zero_crossings);

	resampler_kind kind() const { return m_kind; }
	int channels() const { return m_channels; }
	int zero_crossings() const { return m_zero_crossings; }

	// Input frames for each output frame from the next output frame on. A ratio of 1 copies the input
	// as it is.
	void set_ratio(double ratio);
	double ratio() const { return m_ratio; }

	// The ratio of a fixed conversion from the input's rate to the output's, in Hz. The positions of
	// the output frames are then exact, as the ratio's double is not, so the output has the length
	// the rates give.
	void set_rates(int input_rate, int output_rate);

	// Takes the input frames and appends to out the output frames they complete
	void process(const float* input, size_t frames, std::vector<float>& out);

	// Appends to out the output frames that the input given so far accounts for, up to the end of
	// its last frame, as if silence followed it. Then the resampler starts over.
	void flush(std::vector<float>& out);

	// Forgets the input, such as for a seek
	void reset();

	// Input frames between the next output frame's position and the end of the input given
	double latency() const;

private:
	// The half width of the filter in input frames at the ratio, and its cutoff relative to the
	// input's Nyquist rate
	int reach(double ratio) const;
	double cutoff(double ratio) const;

	void append(const float* input, size_t frames);
	void compact();

	// Appends the output frames whose positions come before the end and whose filters have their input
	void produce(std::vector<float>& out, double end);
	void output_frame(float* result, double cutoff, int half);

	// Starts counting the steps from the next output frame's position, for a new ratio
	void restart_steps();
	void update_position();

	resampler_kind m_kind;
	int m_channels;
	int m_zero_crossings;
	double m_ratio = 1;

	// The input, one plane for each channel, from the oldest frame a filter may still read. The planes
	// have room after m_size, which stays silent, so a filter may read past the input.
	std::vector<std::vector<float>> m_planes;
	size_t m_size = 0;
	double m_position = 0; // of the next output frame, in frames from the planes' start
	int m_history = 0;     // input frames to keep before the next output's position

	// The next output frame's position is the start plus the steps times the ratio, so rounding
	// neither builds up from frame to frame nor depends on how the input comes in. With the rates
	// known, the steps go in whole numbers of them.
	double m_start = 0;
	int64_t m_steps = 0;
	int64_t m_input_rate = 0; // of a fixed conversion, or 0
	int64_t m_output_rate = 0;

	// The sinc's right half from its center, sampled table_steps times for each zero crossing, and
	// the weights of one output frame's taps
	std::vector<float> m_table;
	std::vector<float> m_weights;

	// The taps' weights for bank_phases + 1 evenly spaced positions between two input frames, at one
	// cutoff, plus the phase-to-phase differences (m_bank_delta[p] = m_bank[p + 1] - m_bank[p]).
	// Weights in between interpolate linearly between two phases. The bank follows a new cutoff once
	// it has held for a while, and until then the weights come from the table.
	std::vector<float> m_bank;
	std::vector<float> m_bank_delta;
	double m_bank_cutoff = 0;
	double m_pending_cutoff = 0;
	int m_pending_outputs = 0;

	void sinc_weights(double frac, double cutoff, int half, size_t taps);
	void build_bank(double cutoff, int half);
};

}
