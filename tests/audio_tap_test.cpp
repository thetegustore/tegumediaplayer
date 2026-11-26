// The audio tap: which frames a read at a time gives, the silence around what was written, and the
// channels it keeps

#include "plugins/audio_tap.hpp"
#include "support/check.hpp"
#include "support/run.hpp"

#include <windows.h>

#include <atomic>
#include <string>
#include <vector>

using namespace tegu;

namespace {

constexpr uint32_t rate = 1000;

// A tap of a name of its own, and a reader of it as another process opens it
struct fixture {
	std::unique_ptr<audio_tap> writer;
	std::unique_ptr<audio_tap> reader;

	fixture() {
		static std::atomic<int> taps = 0;
		std::wstring name = L"Local\\TeguMediaPlayer.AudioTapTest." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(taps++);
		writer = audio_tap::create(name);
		reader = audio_tap::open(name);
		CHECK(writer && reader);
	}

	// Writes mono frames whose values count up from the first, starting to play at the time
	void write_ramp(float first, uint32_t frames, double start_time) {
		std::vector<float> samples(frames);
		for (uint32_t i = 0; i < frames; i++)
			samples[i] = first + float(i);
		writer->write(samples.data(), frames, 1, rate, start_time);
	}

	// The left samples of the frames that end at the time
	std::vector<float> read_left(double time, uint32_t frames, uint32_t* sample_rate = nullptr) {
		std::vector<float> out(size_t(frames) * audio_tap::channels);
		uint32_t got = reader->read(time, out.data(), frames);
		if (sample_rate)
			*sample_rate = got;
		std::vector<float> left;
		for (uint32_t i = 0; i < frames; i++)
			left.push_back(out[size_t(i) * 2]);
		return left;
	}
};

void reads_silence_before_anything_is_written() {
	fixture f;
	uint32_t sample_rate = 1;
	CHECK((f.read_left(10, 4, &sample_rate) == std::vector<float>{0, 0, 0, 0}));
	CHECK(sample_rate == 0);
	CHECK(f.reader->sample_rate() == 0);
}

// Frame 5 of a ramp written to start at 10 s plays at 10.005 s
void a_read_ends_with_the_frame_that_plays_at_the_time() {
	fixture f;
	f.write_ramp(1, 100, 10);
	uint32_t sample_rate = 0;
	CHECK((f.read_left(10.005, 3, &sample_rate) == std::vector<float>{4, 5, 6}));
	CHECK(sample_rate == rate);
	CHECK(f.reader->sample_rate() == rate);
}

void silence_comes_before_and_after_what_was_written() {
	fixture f;
	f.write_ramp(1, 4, 10);
	CHECK((f.read_left(10.001, 4) == std::vector<float>{0, 0, 1, 2}));
	CHECK((f.read_left(10.005, 4) == std::vector<float>{3, 4, 0, 0}));
}

// Writes that follow each other continue the frames, and a later start leaves silence between them
void a_gap_between_writes_is_silent() {
	fixture f;
	f.write_ramp(1, 2, 10);
	f.write_ramp(3, 2, 10.002);
	f.write_ramp(5, 2, 10.007);
	CHECK((f.read_left(10.008, 9) == std::vector<float>{1, 2, 3, 4, 0, 0, 0, 5, 6}));
}

void a_new_sample_rate_starts_over() {
	fixture f;
	f.write_ramp(1, 10, 10);
	std::vector<float> samples = {7, 8};
	f.writer->write(samples.data(), 2, 1, 2000, 20);
	uint32_t sample_rate = 0;
	CHECK((f.read_left(20.0005, 4, &sample_rate) == std::vector<float>{0, 0, 7, 8}));
	CHECK(sample_rate == 2000);
}

void one_channel_plays_on_both_speakers_and_more_keep_the_first_two() {
	fixture f;
	float mono[] = {0.5f};
	f.writer->write(mono, 1, 1, rate, 10);
	float surround[] = {1, 2, 3, 4, 5, 6};
	f.writer->write(surround, 1, 6, rate, 10.001);
	std::vector<float> out(4);
	f.reader->read(10.001, out.data(), 2);
	CHECK((out == std::vector<float>{0.5f, 0.5f, 1, 2}));
}

void null_samples_write_silence() {
	fixture f;
	f.write_ramp(1, 2, 10);
	f.writer->write(nullptr, 2, 2, rate, 10.002);
	CHECK((f.read_left(10.003, 4) == std::vector<float>{1, 2, 0, 0}));
}

void keeps_the_latest_capacity_frames() {
	fixture f;
	f.write_ramp(1, audio_tap::capacity + 10, 0);
	double last = double(audio_tap::capacity + 9) / rate;
	std::vector<float> left = f.read_left(last, audio_tap::capacity);
	CHECK(left.front() == 11 && left.back() == float(audio_tap::capacity + 10));
}

}

int main() {
	const test::test_case tests[] = {
		{"reads_silence_before_anything_is_written", reads_silence_before_anything_is_written},
		{"a_read_ends_with_the_frame_that_plays_at_the_time", a_read_ends_with_the_frame_that_plays_at_the_time},
		{"silence_comes_before_and_after_what_was_written", silence_comes_before_and_after_what_was_written},
		{"a_gap_between_writes_is_silent", a_gap_between_writes_is_silent},
		{"a_new_sample_rate_starts_over", a_new_sample_rate_starts_over},
		{"one_channel_plays_on_both_speakers_and_more_keep_the_first_two", one_channel_plays_on_both_speakers_and_more_keep_the_first_two},
		{"null_samples_write_silence", null_samples_write_silence},
		{"keeps_the_latest_capacity_frames", keeps_the_latest_capacity_frames},
	};
	return test::run_tests(tests);
}
