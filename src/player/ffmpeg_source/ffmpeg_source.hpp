#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "player/ffmpeg_source/decoder.hpp"
#include "player/ffmpeg_source/packet_queue.hpp"
#include "player/media_source.hpp"
#include "player/session.hpp"

#include <memory>
#include <thread>
#include <vector>

namespace tegu {

// Plays files with FFmpeg. The read thread demuxes the streams in use into packet queues, and a
// decoder thread for each stream turns them into frames. Video decodes on the GPU where the device
// and the stream allow it.
class ffmpeg_source final : public media_source {
public:
	ffmpeg_source(session& s, source_host& host) : m_session(s), m_host(host) {}

	ffmpeg_source(const ffmpeg_source&) = delete;
	ffmpeg_source& operator=(const ffmpeg_source&) = delete;

	void run() override;
	void abort() override;

private:
	// ffmpeg_source.cpp: opening the streams and switching what decodes them
	bool open_streams();
	bool open_audio(int stream_index);
	void close_audio();
	void switch_audio_track();
	void switch_video_device();

	// ffmpeg_source_read.cpp: reading, seeking and repeat
	void read_packets();
	void do_seek(double target, seek_mode mode);
	bool loop_to_start();
	void queue_attached_picture();

	// ffmpeg_source_decode.cpp: the decoder threads
	void video_decode_main();
	void audio_decode_main();

	session& m_session;
	source_host& m_host;

	// Set up by open_streams(). The audio stream and decoder change only on the read thread, while
	// the audio decoder thread is stopped.
	av::format_context_ptr m_format;
	AVStream* m_video_stream = nullptr;
	AVStream* m_audio_stream = nullptr;
	std::vector<int> m_audio_tracks; // stream indices
	packet_queue m_video_packets{m_session.video_serial};
	packet_queue m_audio_packets{m_session.audio_serial};
	std::unique_ptr<decoder> m_video_decoder;
	std::unique_ptr<decoder> m_audio_decoder;
	std::thread m_video_thread;
	std::thread m_audio_thread;

	// Repeat reads the file again from the start, with timestamps shifted by m_loop_offset, the
	// length of the passes before. The read thread owns these.
	double m_read_end = NAN; // the latest packet end read, in seconds of stream time
	double m_loop_offset = 0;
	bool m_skip_priming = false; // the next audio packet starts a pass after a loop
};

}
