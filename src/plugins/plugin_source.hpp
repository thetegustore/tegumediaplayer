#pragma once

#include "player/media_source.hpp"
#include "player/session.hpp"
#include "plugins/frame_conversion.hpp"
#include "plugins/plugin_media_info.hpp"
#include "plugins/plugin_process.hpp"
#include "plugins/shared_ring.hpp"
#include "plugins/shared_video_frames.hpp"

#include <atomic>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

namespace tegu {

// Plays a file with a plugin, in the plugin's process. The plugin fills a shared ring for each
// stream, and a thread for each stream moves what arrives into the session's frame queues. A plugin
// that crashes or stops responding ends the file with the reason, and the next file starts its
// process again.
class plugin_source final : public media_source {
public:
	plugin_source(session& s, source_host& host, plugin_process& process, std::string plugin_name);
	~plugin_source() override;

	plugin_source(const plugin_source&) = delete;
	plugin_source& operator=(const plugin_source&) = delete;

	void run() override;
	void abort() override;

private:
	bool open_file();
	// Describes the file in the session, from the plugin's messages and the reply to open
	void publish(const opened_payload& opened);

	// Takes the messages the plugin posted about the file while it plays, which update what the
	// session says the file holds
	void take_messages();
	void describe_file();
	void seek(double target, seek_mode mode);

	// Puts what the plugin posted about playback into the session's statistics, beside the player's
	// own counts of the frames it gets
	void take_statistics();
	void switch_audio_track();

	// Plays the audio track from where the plugin stands, without a seek
	void select_audio_track(int track);

	// Puts the audio track that plays in the window title, when there is a choice of tracks
	void show_audio_track();

	// Frames on the GPU belong to the device their textures were opened on, so a new device opens the file
	// in the plugin again, where it plays
	void change_device();

	// Where playback stands, in seconds from the start of the media, or NAN before anything played
	double position() const;

	// The process crashed or stopped responding. Ends the file with the reason.
	void lose_process(bool hung);
	void fail(std::wstring reason);

	// The streams end where they are, so the player stops
	void end_streams();

	// The threads that move audio blocks and video frames from the rings into the frame queues
	void start_receivers();
	void stop_receivers();
	void receive_audio();
	void receive_video();

	// The plugin looped, so positions after the loop's end fall back into it
	void take_loop(const loop_marker& loop);

	// Whether the media ends before a slot that starts at the time, with the loop marker it carries
	bool reached_end(const loop_marker& loop, double time);

	session& m_session;
	source_host& m_host;
	plugin_process& m_process;
	std::string m_name;
	HANDLE m_wake = nullptr; // set to stop waits once the session aborts
	HANDLE m_stop = nullptr; // set to stop the receiving threads

	// Set up by open_file()
	Microsoft::WRL::ComPtr<ID3D11Device> m_device; // the player's, when the file opened
	plugin_file_messages m_messages;
	plugin_media m_media;
	std::unique_ptr<shared_ring> m_audio;
	std::unique_ptr<shared_ring> m_video;
	std::unique_ptr<shared_video_frames> m_gpu_frames; // for frames on the GPU
	std::optional<frame_conversion> m_conversion;       // for frames in memory
	int m_audio_track = 0;
	bool m_plays_repeat = false;         // the plugin repeats by itself, without a gap
	bool m_selects_audio_tracks = false; // the plugin switches between its audio tracks
	bool m_handles_seek_mode = false;    // the plugin lands a fast seek and an exact seek differently
	bool m_repeat_sent = false;  // what the plugin was last told
	bool m_repeat_at_open = false; // what the open told the plugin
	std::thread m_audio_thread;
	std::thread m_video_thread;
};

}
