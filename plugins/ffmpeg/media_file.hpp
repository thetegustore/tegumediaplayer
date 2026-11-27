#pragma once

#include "ffmpeg/options.hpp"
#include "ffmpeg/packet_decoder.hpp"
#include "ffmpeg/video_output.hpp"
#include "player/video_seek_skip.hpp"

#include <tegu/plugin.h>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace tegu::ffmpeg_plugin {

// A file the plugin plays. Its functions are those of the plugin interface, which the plugin process
// calls from one thread. A worker thread of the file's own reads the packets and decodes the video a
// few frames ahead, as the built-in player's threads do, so audio never waits behind a video frame
// that takes long to decode. The audio decodes in the calls that ask for it, from the packets the
// worker read for it.
//
// Video decodes on the GPU into the player's NV12 or P010 textures when the device, the setting and
// the stream allow it, and in memory otherwise. The file decodes the first video frame while it
// opens, before the worker starts, which tells it which of those the video takes.
class media_file {
public:
	// Opens the file and fills in what it holds. Returns null with the reason on failure.
	static std::unique_ptr<media_file> open(const tegu::host& host, const char* path, tegu_media& media, std::string& error);

	~media_file();

	media_file(const media_file&) = delete;
	media_file& operator=(const media_file&) = delete;

	int read_audio(tegu_audio_block& block);
	int read_video(tegu_video_frame& frame);
	// An exact seek passes over what ends before the time here, as the player would, while a fast one
	// starts at the keyframe
	int seek(double seconds);
	void set_seek_mode(bool fast) { m_fast_seek = fast; }
	int select_audio_track(int index);
	void set_repeat(bool on);

	// Takes a change of the settings while the file plays
	void settings_changed();

private:
	explicit media_file(const tegu::host& host) : m_host(host) {}

	const options& settings() const { return *static_cast<const options*>(m_host.settings()); }

	bool open_audio(int stream_index, std::string& error);
	bool open_video(int stream_index, std::string& error);

	// Decodes the next video frame into m_frame, on the thread that opens the file. Returns false at
	// the end of the stream.
	bool decode_video();

	// Moves the next frame the worker decoded into m_frame. Returns false at the end of the stream.
	bool take_decoded();

	// The worker thread's loop, whether it has video to decode, and whether the audio has too few
	// packets read ahead
	void worker_main();
	bool wants_video() const;
	bool wants_audio_packets() const;

	// Stops the worker at the top of its loop, for what changes the demuxer or the decoders, and lets
	// it go on again
	void pause_worker();
	void resume_worker();

	// Converts the decoded audio frame into m_samples, and returns the frames it gave
	int convert_audio(const AVFrame* frame);

	// Reads the next packet into its decoder. At the end of the file, it starts the next pass when
	// repeat is on, and else ends both decoders and returns false.
	bool read_packet();
	bool loop_to_start();

	// Seeks the file, with the decoders and conversions starting over and the frames decoded ahead
	// gone. Returns false when the file can't seek. The worker is paused or not started.
	bool seek_to(double seconds);

	// Reads on from where the player stands with a video decoder of the setting, by seeking back to
	// where both streams are and passing over what the player already has
	void reopen_video();

	// Stream time in seconds as time in the media
	double media_time(int64_t timestamp, AVRational time_base) const;

	void post_frame_info(const AVFrame* frame);
	void post_statistics();

	const tegu::host& m_host;
	av::format_context_ptr m_format;
	av::packet_ptr m_packet{av_packet_alloc()};
	double m_start_time = 0;
	bool m_repeat = false;
	bool m_fast_seek = false; // for the next seek
	bool m_ended = false;           // the demuxer reached the end and both decoders were told
	bool m_read_this_pass = false;  // a packet came since the file started or looped, so a loop isn't empty

	// Audio, converted to interleaved float at the rate and channels of the track that opened first
	std::vector<int> m_audio_tracks; // stream indices
	AVStream* m_audio_stream = nullptr;
	std::unique_ptr<packet_decoder> m_audio;
	AVChannelLayout m_audio_layout = {};
	int m_audio_rate = 0;
	av::swr_ptr m_swr;
	AVChannelLayout m_swr_layout = {};
	int m_swr_format = -1;
	int m_swr_rate = 0;
	av::frame_ptr m_audio_frame{av_frame_alloc()};
	std::vector<float> m_samples;
	double m_audio_next = NAN; // where the audio given so far ends
	double m_audio_resume = NAN; // after reopening the video, audio before this time was given already
	double m_audio_drop_before = NAN; // after an exact seek, audio blocks that end before this go
	bool m_skip_priming = false; // the next audio packet starts a pass after a loop

	// Video
	AVStream* m_video_stream = nullptr;
	std::unique_ptr<packet_decoder> m_video;
	std::optional<video_output> m_output;
	av::frame_ptr m_frame{av_frame_alloc()};
	bool m_frame_waiting = false; // m_frame holds the frame decoded while the file opened
	double m_nominal_duration = 0;
	double m_video_next = NAN;   // where the video given so far ends
	double m_video_resume = NAN; // after reopening the video, frames before this time were given already
	video_seek_skip m_seek_skip; // after an exact seek
	bool m_gpu = false;          // the setting the video decoder opened with

	// The worker, and what it shares with the calls. The mutex guards the demuxer and the members
	// read_packet changes, the frames decoded ahead, and the requests. The video decoder belongs to
	// the worker while it runs.
	std::mutex m_mutex;
	std::condition_variable m_changed;
	std::deque<av::frame_ptr> m_decoded;
	bool m_video_done = false; // the video decoder ended
	bool m_pause_requested = false;
	bool m_worker_paused = false;
	bool m_stop = false;

	// What the player was last told, and what it is told next
	tegu_frame_info m_frame_info = {}; // compared byte for byte, so padding stays zero
	int64_t m_video_skipped = 0;
	uint64_t m_statistics_at = 0; // milliseconds of GetTickCount64
	std::string m_pixel_format;
	bool m_frames_on_gpu = false;

	std::thread m_worker; // starts once the file opened, and stops before the rest goes
};

}
