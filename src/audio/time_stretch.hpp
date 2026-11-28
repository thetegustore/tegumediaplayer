#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tegu {

class real_fft;

// Changes the speed of interleaved audio without changing its pitch, by WSOLA, the waveform similarity
// overlap-add of Verhelst and Roelands, with the window and search FFmpeg's atempo filter uses. The
// output is made of windows of the input, each overlapping the one before by half. Each window starts
// near the input position the speed gives, where it best matches the input that followed the window
// before. At speed 1 the output is the input.
class time_stretch {
public:
	time_stretch(int channels, int sample_rate);
	~time_stretch();

	int channels() const { return int(m_channels); }

	// Takes the input frames and appends to out the next hop of output, when the input given so far
	// completes it. Speed s gives 1/s output frames for each input frame, and may change between any
	// two calls. Input that completes more hops waits for the next calls, so audio held at a very low
	// speed plays at the speed that comes after it.
	void process(const float* input, size_t frames, double speed, std::vector<float>& out);

	// Frames in each hop, which process() appends at most once
	size_t hop() const { return m_hop; }

	// Appends to out the output frames that the input given so far accounts for at the last speed, as
	// if silence followed it. Then the stretch starts over.
	void flush(std::vector<float>& out);

	// Forgets the input, such as for a seek
	void reset();

	// Input frames between the position of the next output frame and the end of the input given. The
	// position is the one the speed gives, from which the window may start up to half a window
	// apart.
	double latency() const;

private:
	int64_t input_end() const { return m_input_start + int64_t(m_input.size() / m_channels); }
	const float* frame_at(int64_t position) const { return m_input.data() + size_t(position - m_input_start) * m_channels; }

	// Makes the next hop of output when the input reaches a hop past where it starts
	bool step(std::vector<float>& out);

	// The start between lowest and highest whose first hop best matches the hop at continuation
	int64_t best_start(int64_t continuation, int64_t lowest, int64_t highest);

	// The sum of the channels of the frames from the position on
	void mono(int64_t position, size_t frames, float* out) const;

	size_t m_channels;
	size_t m_window; // frames in each window
	size_t m_hop;    // frames of output for each window, half of it
	size_t m_search; // frames a window may start before or after the position the speed gives
	std::vector<float> m_hann;

	std::vector<float> m_input; // from m_input_start on
	int64_t m_input_start = 0;
	int64_t m_previous = 0; // where the last window started
	double m_nominal = 0;   // where the next window would start without the search
	double m_speed = 1;

	std::unique_ptr<real_fft> m_fft;
	std::vector<float> m_reference, m_candidates, m_reference_spectrum, m_candidates_spectrum;
};

}
