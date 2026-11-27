// Decoded audio frames shorter than a length are merged before they go into the queue

#include "player/audio_frame_merger.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

// At this rate, a length of 0.02 seconds is 20 samples
constexpr int rate = 1000;

// A merger into a queue, with the length it asks for and a count of how often it asked
struct fixture {
	frame_queue<audio_frame> queue{8};
	double length = 0.02;
	int asked = 0;
	audio_frame_merger merger{queue, [this] {
		asked++;
		return length;
	}};
};

// A stereo frame whose samples count up from first, with the second channel's 100 higher
audio_frame make_frame(int samples, float first = 0, int sample_rate = rate) {
	audio_frame frame;
	frame.sample_rate = sample_rate;
	frame.channels = 2;
	for (int i = 0; i < samples; i++) {
		for (int ch = 0; ch < 2; ch++)
			frame.samples.push_back(first + float(i) + float(ch * 100));
	}
	return frame;
}

bool put(fixture& f, int samples, int serial = 0, double pts = 0, int sample_rate = rate) {
	audio_frame frame = make_frame(samples, 0, sample_rate);
	return f.merger.put(frame, serial, pts);
}

void short_frames_merge_until_they_last_long_enough() {
	fixture f;
	CHECK(put(f, 5, 0, 1.0));
	CHECK(put(f, 5, 0, 1.005));
	CHECK(put(f, 5, 0, 1.010));
	CHECK(f.queue.size() == 0);
	CHECK(put(f, 5, 0, 1.015));
	CHECK(f.queue.size() == 1);
	auto* q = f.queue.peek();
	CHECK(q->frame.frames() == 20);
	CHECK(q->pts == 1.0);
	CHECK(q->duration == 0.02);
}

void merged_samples_keep_their_order() {
	fixture f;
	for (int i = 0; i < 4; i++) {
		audio_frame frame = make_frame(5, float(i * 5));
		CHECK(f.merger.put(frame, 0, 0));
	}
	auto* q = f.queue.peek();
	CHECK(q && q->frame.frames() == 20);
	bool in_order = true;
	for (int i = 0; q && i < 20; i++) {
		for (int ch = 0; ch < 2; ch++)
			in_order = in_order && q->frame.samples[size_t(i * 2 + ch)] == float(i + ch * 100);
	}
	CHECK(in_order);
}

void a_long_frame_goes_in_as_it_is() {
	fixture f;
	audio_frame frame = make_frame(30);
	const float* samples = frame.samples.data();
	CHECK(f.merger.put(frame, 0, 2.0));
	CHECK(f.queue.size() == 1);
	CHECK(f.queue.peek()->frame.samples.data() == samples);
	CHECK(f.queue.peek()->pts == 2.0);
}

void held_samples_go_in_before_a_long_frame() {
	fixture f;
	CHECK(put(f, 5, 0, 1.0));
	CHECK(put(f, 5, 0, 1.005));
	CHECK(put(f, 30, 0, 1.010));
	CHECK(f.queue.size() == 2);
	CHECK(f.queue.peek()->frame.frames() == 10);
	CHECK(f.queue.peek()->pts == 1.0);
	CHECK(f.queue.peek_next()->frame.frames() == 30);
}

void held_samples_go_in_before_another_format() {
	fixture f;
	CHECK(put(f, 5, 0, 0, rate));
	CHECK(put(f, 5, 0, 0, 2 * rate));
	CHECK(f.queue.size() == 1);
	CHECK(f.queue.peek()->frame.sample_rate == rate);
	CHECK(f.queue.peek()->frame.frames() == 5);
}

void a_new_serial_drops_the_held_samples() {
	fixture f;
	CHECK(put(f, 5, 0));
	CHECK(put(f, 6, 1));
	CHECK(f.merger.flush());
	CHECK(f.queue.size() == 1);
	CHECK(f.queue.peek()->serial == 1);
	CHECK(f.queue.peek()->frame.frames() == 6);
}

void the_length_is_asked_once_for_each_queued_frame() {
	fixture f;
	for (int i = 0; i < 8; i++)
		CHECK(put(f, 5));
	CHECK(put(f, 30));
	CHECK(f.queue.size() == 3);
	CHECK(f.asked == 3);
}

void held_samples_keep_the_length_they_started_with() {
	fixture f;
	CHECK(put(f, 15));
	f.length = 0.1;
	CHECK(put(f, 15)); // fits the room of the first length, so ends the frame
	CHECK(f.queue.size() == 1);
	CHECK(f.queue.peek()->frame.frames() == 30);
	CHECK(put(f, 15)); // the new length holds this one
	CHECK(f.queue.size() == 1);
}

void a_frame_at_the_held_length_ends_the_held_samples() {
	fixture f;
	CHECK(put(f, 15));
	f.length = 0.1;
	CHECK(put(f, 25)); // longer than the held samples' length, though not the new one
	CHECK(f.queue.size() == 1);
	CHECK(f.queue.peek()->frame.frames() == 15);
	CHECK(f.merger.flush());
	CHECK(f.queue.size() == 2);
	CHECK(f.queue.peek_next()->frame.frames() == 25);
}

void flush_puts_the_held_samples() {
	fixture f;
	CHECK(put(f, 5));
	CHECK(f.merger.flush());
	CHECK(f.queue.size() == 1);
	CHECK(f.queue.peek()->duration == 0.005);
	CHECK(f.merger.flush());
	CHECK(f.queue.size() == 1);
}

void an_aborted_queue_takes_nothing() {
	fixture f;
	f.queue.abort();
	CHECK(!put(f, 30));
	CHECK(put(f, 5)); // held
	CHECK(!f.merger.flush());
	CHECK(f.queue.size() == 0);
}

}

int main() {
	const test::test_case tests[] = {
		{"short_frames_merge_until_they_last_long_enough", short_frames_merge_until_they_last_long_enough},
		{"merged_samples_keep_their_order", merged_samples_keep_their_order},
		{"a_long_frame_goes_in_as_it_is", a_long_frame_goes_in_as_it_is},
		{"held_samples_go_in_before_a_long_frame", held_samples_go_in_before_a_long_frame},
		{"held_samples_go_in_before_another_format", held_samples_go_in_before_another_format},
		{"a_new_serial_drops_the_held_samples", a_new_serial_drops_the_held_samples},
		{"the_length_is_asked_once_for_each_queued_frame", the_length_is_asked_once_for_each_queued_frame},
		{"held_samples_keep_the_length_they_started_with", held_samples_keep_the_length_they_started_with},
		{"a_frame_at_the_held_length_ends_the_held_samples", a_frame_at_the_held_length_ends_the_held_samples},
		{"flush_puts_the_held_samples", flush_puts_the_held_samples},
		{"an_aborted_queue_takes_nothing", an_aborted_queue_takes_nothing},
	};
	return test::run_tests(tests);
}
