#pragma once

#include "audio/ambisonics.hpp"
#include "audio/audio_conversion.hpp"
#include "audio/audio_frame.hpp"
#include "audio/crossfeed.hpp"
#include "audio/crossover.hpp"
#include "audio/hrtf.hpp"
#include "audio/peak_limiter.hpp"
#include "audio/time_stretch.hpp"
#include "player/clock.hpp"
#include "player/frame_queue.hpp"
#include "player/media_info.hpp"
#include "player/media_source.hpp"
#include "player/player.hpp"
#include "video/video_frame.hpp"

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tegu {

// Decoded frames waiting to be shown. Hardware decoders get this many surfaces on top of what they
// need themselves, plus one for a frame held back during an exact seek.
inline constexpr int video_queue_frames = 3;
inline constexpr int audio_queue_frames = 9;

// A full audio queue holds this many of the output's largest requests at the playing speed, so the
// output can take one while the source decodes the next, and at least the player's stream buffer.
// Sources merge short decoded frames until the queue's frames are long enough for that.
inline constexpr int audio_queue_requests = 2;

// State of the audio output thread
struct audio_output_state {
	// The resampler, for the input's rate and channels, and the speed the buffer plays at. With keep
	// pitch, the resampler leaves the speed to the time stretch after it, which is made with it.
	std::unique_ptr<resampler> resample;
	std::unique_ptr<time_stretch> stretch;
	int in_rate = 0;
	double speed = 1;

	// The mixes of the input's speakers into the device's and into stereo for visualizers, the
	// subwoofer crossover on the device's speakers, headphone virtualization / ambisonic rendering,
	// stereo crossfeed, and what they were made for
	std::unique_ptr<channel_mix> mix;
	std::unique_ptr<channel_mix> tap_mix;
	std::unique_ptr<subwoofer_crossover> crossover;
	std::shared_ptr<const hrtf_set> hrtf; // that virtualizer and ambisonics were made from
	std::unique_ptr<hrtf_virtualizer> virtualizer;
	std::unique_ptr<ambisonic_renderer> ambisonics;
	std::unique_ptr<crossfeed> crossfeed_filter;
	speaker_layout in_speakers;
	ambisonic_format in_ambisonic;
	audio_output::format out;
	audio_conversion conversion;

	// Resampled samples in the input's channels, optional binaural stereo from HRTF/ambisonics,
	// then mixed into the device's and into stereo, not yet sent to the device
	std::vector<float> resampled;
	std::vector<float> stretched;
	std::vector<float> binaural;
	std::vector<float> buffer;
	std::vector<float> tap_buffer;
	uint32_t pos = 0;
	uint32_t count = 0;
	double pts = NAN; // of buffer[0]
	double next_pts = NAN;
	int serial = -1;
	double drop_until = NAN;
	bool resampler_drained = false; // the resampler gave back what it held at the end of the stream

	peak_limiter limiter;
};

// State of the presenter thread
struct presenter_state {
	double frame_timer = 0;
	double last_pts = NAN;
	double last_duration = 0;
	int shown_serial = -1;
	bool was_paused = false;
	double pause_start = 0;
};

// Counts of how playback goes, from the file opening on, which the threads that do the counted work
// keep and any thread reads
struct session_statistics {
	std::atomic<int64_t> bytes_read = 0;
	std::atomic<double> read_rate = 0; // bits per second over the last second
	std::atomic<int64_t> video_decoded = 0;
	std::atomic<int64_t> video_shown = 0;
	std::atomic<int64_t> video_skipped = 0;
	std::atomic<int64_t> video_skipped_by_source = 0; // frames a plugin decoded and dropped, beside those the player skips
	std::atomic<int64_t> audio_decoded = 0;
	std::atomic<int64_t> audio_gaps = 0;

	std::atomic<bool> gpu_decoding = false;

	// The name of the decoded video's pixel format, as FFmpeg names its formats
	void set_video_format_name(std::string name) {
		std::lock_guard lock(m_format_name_mutex);
		m_video_format_name = std::move(name);
	}

	std::string video_format_name() const {
		std::lock_guard lock(m_format_name_mutex);
		return m_video_format_name;
	}

private:
	mutable std::mutex m_format_name_mutex;
	std::string m_video_format_name;
};

// Everything about one opened file. The session lives from player::open() to player::close(). The
// source reads the file into the frame queues, and the player plays what they hold.
struct session {
	session(std::wstring file_path, double start, std::vector<std::string> languages, std::function<void()> on_video_frame)
		: path(std::move(file_path)), start_position(start), audio_languages(std::move(languages)), video_frames(video_queue_frames, std::move(on_video_frame)), audio_frames(audio_queue_frames) {}

	std::wstring path;
	std::string handler; // the ID of the plugin that plays the file, or empty when none does
	int sub_track = 0;   // the part of the file that plays, for a plugin
	std::wstring playlist; // the playlist file the file came from, empty when it didn't come from one
	double start_position = 0; // seconds into the media where playback starts
	std::vector<std::string> audio_languages; // the audio track to open first, in order of preference
	std::atomic<bool> abort = false;

	// What the file holds, which the source publishes before it sets opened. The audio stream can
	// change later, when the source switches tracks, and a plugin can tell more about the file, such
	// as its length, while it plays, which replaces the info and the duration.
	std::atomic<bool> opened = false;
	std::atomic<std::shared_ptr<const media_info>> info;
	std::atomic<bool> has_video = false;
	std::atomic<bool> has_audio = false;
	speaker_layout audio_speakers;    // of each channel of the audio, empty when ambisonic
	ambisonic_format audio_ambisonic; // active when the audio is ambisonic
	int audio_sample_rate = 0;        // of the audio as the file has it, in Hz
	bool video_is_picture = false; // a single picture, such as cover art, rather than moving video
	int video_stream = -1;         // index in the file of the video that plays, or -1
	std::atomic<int> audio_stream = -1;
	int audio_track_count = 0;
	std::atomic<int> audio_track = 0; // that plays, for a plugin's file
	int sub_track_count = 0;
	double start_time = 0;
	std::atomic<double> duration = NAN;
	double max_frame_duration = 10;
	int rotation = 0; // clockwise quarter turns

	// Each stream's serial goes up when the source flushes the stream for a seek. Frames carry the
	// serial they were decoded under, and the player drops frames from an older one.
	std::atomic<int> video_serial = 0;
	std::atomic<int> audio_serial = 0;

	frame_queue<video_frame> video_frames;
	frame_queue<audio_frame> audio_frames;

	// The external clock is the master when there is no audio. It follows the video clock.
	clock video_clock{video_serial};
	clock audio_clock{audio_serial};
	clock external_clock{video_serial};

	double master_time() const { return has_audio ? audio_clock.get() : external_clock.get(); }
	double position_time() const { return has_audio ? audio_clock.shown() : external_clock.shown(); } // for the user to see

	void set_speed(double speed) {
		video_clock.set_speed(speed);
		audio_clock.set_speed(speed);
		external_clock.set_speed(speed);
	}

	// Requests from the UI thread to the source
	std::mutex request_mutex;
	std::condition_variable request_cv;
	bool seek_pending = false;
	bool seek_running = false; // taken by the source, queues not flushed yet
	double seek_target = 0;
	seek_mode seek_kind = seek_mode::exact;
	bool audio_switch_pending = false;
	bool device_switch_pending = false; // the video opens again, for a new device

	// Whether a seek waits for the source or runs there
	bool seek_requested() {
		std::lock_guard lock(request_mutex);
		return seek_pending || seek_running;
	}

	// Seeking. Decoders drop output before drop_before, in seconds of stream time, for the serial
	// they first see after a seek.
	std::atomic<double> drop_before = NAN;
	std::atomic<double> last_seek_target = NAN;
	std::atomic<int> shown_serial = -1;
	std::atomic<double> shown_time = NAN; // of the frame on screen, from the start of the media
	std::atomic<double> shown_duration = 0;

	// With repeat on, the media plays its loop again, from loop_start to loop_start + loop_length,
	// and the frames of each pass go on in time from the pass before. The source sets both once the
	// media has looped, and before that loop_length is 0. A file that repeats as a whole loops from
	// its start.
	std::atomic<double> loop_start = 0;
	std::atomic<double> loop_length = 0;

	// Seconds from the start of the media for a time that may fall in a later pass
	double media_time(double seconds) const {
		double start = loop_start;
		double length = loop_length;
		return length > 0 && seconds >= start + length ? start + std::fmod(seconds - start, length) : seconds;
	}

	// Repeat turning off ends the media at the end of the pass that plays, though the source has
	// already read, and may have decoded, passes after it. From the stream time end_bound on, frames
	// are dropped and the streams count as finished. It is NAN while the media goes on to its own end.
	std::atomic<double> end_bound = NAN;

	// Whether a frame that starts at the stream time comes after the media's end
	bool past_end(double time) const {
		double bound = end_bound;
		return !std::isnan(bound) && time >= bound;
	}

	// The stream time at which the pass that plays at the stream time ends, or NAN before the media
	// has looped, when there is no pass after it
	double pass_end(double time) const {
		double length = loop_length;
		if (!(length > 0))
			return NAN;
		double first_end = start_time + loop_start + length;
		if (!(time >= first_end))
			return first_end;
		return first_end + (std::floor((time - first_end) / length) + 1) * length;
	}

	// Ends the media at the bound, or sooner if it already ends sooner. A bound of NAN changes nothing.
	void end_media_at(double bound) {
		if (std::isnan(bound))
			return;
		double current = end_bound;
		while ((std::isnan(current) || bound < current) && !end_bound.compare_exchange_weak(current, bound)) {
		}
	}

	// Serial whose stream the source decoded to the end, for each stream
	std::atomic<int> video_finished = -1;
	std::atomic<int> audio_finished = -1;

	// Serial whose audio the output took to its last sample, and the stream time at which the last
	// sample the output took ends. The audio ends once the audio clock reaches it, not when the
	// output took it, since the output plays what it holds after that.
	std::atomic<int> audio_drained = -1;
	std::atomic<double> audio_taken_until = NAN;

	std::atomic<bool> paused = false;
	std::atomic<bool> step = false;
	std::atomic<bool> stepped = false; // frames were stepped since the last pause
	std::atomic<bool> ended = false;

	// Text for the window title
	mutable std::mutex info_mutex;
	std::wstring error;
	std::wstring audio_label;

	audio_output_state audio_out;
	presenter_state presenter;
	session_statistics stats;

	// Declared after the state the source refers to, so the source is destroyed first
	std::unique_ptr<media_source> source;
	std::thread read_thread; // runs the source
};

}
