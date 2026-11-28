#pragma once

#include "audio/audio_conversion.hpp"
#include "audio/audio_output.hpp"
#include "audio/hrtf_loader.hpp"
#include "export/export_format.hpp"
#include "export/pcm_source.hpp"
#include "player/media_source.hpp"
#include "player/replay_gain.hpp"
#include "player/seek_mode.hpp"
#include "player/stream_buffer.hpp"
#include "plugins/audio_tap.hpp"
#include "plugins/file_handlers.hpp"
#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_process.hpp"
#include "plugins/plugin_visualizer.hpp"
#include "util/pixel_image.hpp"
#include "video/video_options.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

struct ID3D11Device;

namespace tegu {

struct session;
class renderer;

struct media_info;

// How the open file plays, for people to read. The counts start when the file opens.
struct playback_statistics {
	int video_stream = -1; // index in the file of the video that plays, or -1 for none
	int audio_stream = -1;
	bool gpu_decoding = false;   // the video decodes on the graphics card
	std::string video_format;    // the name of the pixel format of the decoded video, if known
	audio_output::format output; // what the audio device plays, all zero while none is open
	audio_output::device_detail output_detail; // how the device plays it

	int64_t bytes_read = 0;
	double read_rate = 0; // bits per second over the last second
	int64_t video_decoded = 0;
	int64_t video_shown = 0;
	int64_t video_skipped = 0; // decoded too late to show
	int64_t audio_decoded = 0;
	int64_t audio_gaps = 0; // times the device asked for audio that wasn't decoded yet
};

// Plays one media file at a time, with video in a window and audio on an output device.
//
// All public functions are called from the UI thread. The player posts state_message to the
// notify window whenever the title, the error text or the ended state changes.
class player : private source_host {
public:
	static constexpr UINT state_message = WM_APP + 1;

	// Without an audio output, audio plays on the default device.
	player(HWND video_window, HWND notify_window, std::unique_ptr<audio_output> audio = nullptr);
	~player();

	player(const player&) = delete;
	player& operator=(const player&) = delete;

	// Starts playing the file at the start position, in seconds from the start of the media, with the
	// handler, the ID of the plugin that plays it. With a plugin the player doesn't have, or no longer
	// uses, the file fails to open. The plugin plays the sub-track of the file, from 0 on. The playlist
	// file the file came from, if any, can give it a cover picture.
	void open(const std::wstring& path, double start, const std::string& handler, int sub_track = 0, const std::wstring& playlist = {});

	// The handler of the open file, or empty when none is open
	std::string handler() const;

	// The sub-track that plays, and how many the open file has, 0 or 1 for a file of one. The info's
	// sub_tracks names them.
	int sub_track() const;
	int sub_track_count() const;
	void close();

	// The open file, or empty when none is open
	std::wstring path() const;

	bool has_media() const;
	bool paused() const;
	bool ended() const;

	// Whether the file couldn't be opened, or an error stopped it while it played
	bool failed() const;
	void set_paused(bool paused);
	void toggle_pause();

	// Seconds from the start of the media. NAN when unknown.
	double position() const;
	double duration() const;
	void seek(double seconds, seek_mode mode);

	// Shows the next or the previous frame, and pauses.
	void step_frame();
	void step_back_frame();

	// Time of the video frame on screen, in seconds from the start of the media. NAN while no
	// frame of the media is shown.
	double frame_time() const;

	// Writes the video frame on screen to a PNG file at its display size. Returns false when no
	// frame is shown or the file can't be written.
	bool save_frame(const std::wstring& path);

	// Writes what the video window shows to a PNG file at the window's size.
	bool save_view(const std::wstring& path);

	// The picture shown while no file is open and while a file without video plays. An empty
	// picture is ignored.
	void set_audio_picture(pixel_image picture);

	// Switches to the next audio track, after the last one back to the first.
	void cycle_audio_track();

	// Volume on a perceptual scale, where 0 is silent and 1 plays the file at its own level. Values
	// above 1 amplify it. Setting a negative volume sets 0.
	float volume() const { return m_volume; }
	void set_volume(float volume);
	bool muted() const { return m_muted; }
	void set_muted(bool muted);

	// How fast the media plays, with 1 for its own speed. The audio keeps its pitch or follows the
	// speed, as the conversion's keep_pitch says. A speed that isn't a finite number above 0 is
	// ignored.
	double speed() const { return m_speed; }
	void set_speed(double speed);

	// Samples past full scale always get cut off at it. With the limiter on, loud passages are
	// turned down smoothly before they get there.
	bool limiter() const { return m_limiter; }
	void set_limiter(bool on) { m_limiter = on; }

	// How the file's ReplayGain tags set its level, on top of the volume. A change takes effect at
	// once.
	replay_gain_options replay_gain() const { return *m_replay_gain.load(); }
	void set_replay_gain(const replay_gain_options& options) { m_replay_gain = std::make_shared<const replay_gain_options>(options); }

	// How the audio is resampled and mixed into the device's speakers. A change takes effect at once,
	// and a change of the resampler starts it over.
	audio_conversion conversion() const { return *m_audio_conversion.load(); }
	void set_conversion(const audio_conversion& conversion);

	// Plays audio on the device with this endpoint ID, or on the default device for an empty ID or
	// while the device is missing
	void set_audio_device(const std::wstring& id);

	// Asks the audio device for a buffer this many seconds long. A change restarts the output, and
	// the device may give a longer buffer.
	void set_audio_buffer(double seconds);

	// Holds at least this many seconds of decoded audio ahead of the device, so a plugin that stalls
	// for less plays on without a gap. A plugin's own settings are heard that much later. A length
	// that isn't a finite number of 0 or more is ignored.
	void set_stream_buffer(double seconds);

	// How the audio plays on the device: shared, exclusive or through spatial sound
	void set_output_mode(output_mode mode);

	// Seconds the speakers take to play audio on top of what the device reports, such as over
	// Bluetooth. The audio counts as heard that much later, and video waits for it. A delay that
	// isn't a finite number of 0 or more is ignored.
	double audio_delay() const { return m_audio_delay; }
	void set_audio_delay(double seconds);

	// Language tags, such as "jpn", in order of preference. Opening a file starts on the first audio
	// track tagged with one of them, else on the track the source picks.
	void set_audio_languages(std::vector<std::string> languages);

	void set_video_options(const video_options& options);

	// With repeat on, playback starts over at the end instead of pausing there.
	bool repeat() const override { return m_repeat; }
	void set_repeat(bool repeat);

	// File name and track details for the window title, or the reason the file didn't open or stopped.
	std::wstring title() const;

	// What the open file holds, or null until it has opened
	std::shared_ptr<const media_info> info() const;

	// Whether the open file has audio, which an export reads
	bool has_audio() const;

	// How to open the audio the open file plays, as an export reads it. The source is made by the
	// function, on whichever thread calls it, and plays apart from the player's playback. The function
	// returns null with the reason in the error when it can't open the audio. Empty for no file with
	// audio.
	using export_source_factory = std::function<std::unique_ptr<pcm_source>(std::string& error)>;
	export_source_factory export_source() const;

	// The rate and the speakers of the open file's audio, which an export starts from. Zeros without
	// a file with audio.
	pcm_source::format export_source_format() const;

	// The formats the usable plugins' encoders write, with the settings the user gave each plugin
	std::vector<export_format> export_formats() const;

	// All counts are zero until a file has opened.
	playback_statistics statistics() const;

	// The video window changed size, needs repainting, or may show on another monitor.
	void video_window_changed();

	// The plugins files can open with. Each plays files in its own process, which runs the host
	// executable with plugin_host_argument.
	void set_plugins(std::vector<plugin_description> plugins, std::filesystem::path host_executable, plugin_timeouts timeouts = {});

	const std::vector<plugin_description>& plugins() const { return m_plugins; }

	// The values the user set for each plugin, by plugin ID. A running plugin gets a change at once.
	void set_plugin_settings(const std::map<std::string, plugin_setting_values>& values);

	// Starts the processes of the plugins, by plugin ID, ahead of the files they play, so the first
	// of those files doesn't wait for its plugin to start and load
	void start_plugins(const std::vector<std::string>& ids);

	// The plugins the player still uses, in the order set_plugins() gave them. A plugin whose process
	// keeps crashing or hanging is left out until the player starts again.
	std::vector<plugin_description> usable_plugins() const;

	// Stops the processes of plugins that played no file for the idle time of the timeouts, so they
	// don't hold memory. Call it now and then, such as each time the window refreshes. A process starts
	// again for the plugin's next file.
	void stop_idle_plugins();

	// The visualizer that draws in place of the picture while a file without video is open: a
	// visualizer plugin's ID, or empty for none. A plugin the player doesn't have, or that isn't a
	// visualizer, shows none.
	void set_visualizer(const std::string& id);
	std::string visualizer() const;

	// Why the visualizer shows nothing, such as after it crashed, or empty while it works or none is
	// set. Opening another file tries it again.
	std::wstring visualizer_error() const;

private:
	std::shared_ptr<session> current() const;
	void apply_pause(session& s, bool paused);

	// What the source of a session asks of the player
	ID3D11Device* wait_for_device(const session& s) override;
	void audio_started(session& s) override;
	double audio_frame_seconds() const override;
	void flush_audio_output() override;
	void notify() override;
	void wake_presenter() override;
	void request_seek(session& s, double seconds, seek_mode mode) override;

	// The audio output thread asks for resampled samples for the device
	void fill_audio(session& s, float* out, uint32_t frames, const audio_output::format& fmt, double delay);
	bool refill_audio(session& s, const audio_output::format& fmt);

	// At the end of the stream, the samples the resampler still holds, which it gives back only when
	// told that no more input comes. Returns false once there are none, and then marks the stream's
	// audio as taken to its end.
	bool drain_resampler(session& s, const audio_output::format& fmt);

	// The presenter thread shows video frames on time and reports the end of playback
	void present_main();
	std::unique_ptr<renderer> make_renderer();
	double present(session& s, renderer* r, bool& redraw);
	void check_ended(session& s);

	HWND m_video_window;
	HWND m_notify_window;

	mutable std::mutex m_session_mutex;
	std::shared_ptr<session> m_session;

	// The HRTF set the audio thread renders headphones with, which outlives the output's thread
	hrtf_loader m_hrtf;

	std::unique_ptr<audio_output> m_audio;
	std::atomic<float> m_volume = 1.0f;
	std::atomic<double> m_speed = 1.0;
	std::atomic<bool> m_muted = false;
	std::atomic<bool> m_limiter = true;
	std::atomic<double> m_audio_delay = 0;
	std::atomic<double> m_stream_buffer = default_stream_buffer_milliseconds / 1000.0;
	std::atomic<std::shared_ptr<const audio_conversion>> m_audio_conversion{std::make_shared<const audio_conversion>()};
	std::atomic<std::shared_ptr<const replay_gain_options>> m_replay_gain{std::make_shared<const replay_gain_options>()};

	// Options the source and the presenter thread take up when they next need them
	std::mutex m_options_mutex;
	std::vector<std::string> m_audio_languages;
	video_options m_video_options;
	std::atomic<bool> m_video_options_changed = false;
	std::atomic<bool> m_repeat = false;

	// The presenter thread owns the renderer and its device. While it replaces the renderer, the
	// device isn't ready.
	std::thread m_presenter;
	HANDLE m_presenter_wake = nullptr;
	std::atomic<bool> m_quit = false;
	std::atomic<bool> m_window_changed = false;
	std::mutex m_device_mutex;
	std::condition_variable m_device_cv;
	bool m_device_ready = false;
	ID3D11Device* m_device = nullptr;

	// A save_frame() or save_view() call waiting for the presenter thread
	struct frame_request {
		std::wstring path;
		bool view = false;
		std::promise<bool> done;
	};
	std::mutex m_frame_request_mutex;
	std::unique_ptr<frame_request> m_frame_request;
	bool save_image(const std::wstring& path, bool view);

	// A picture for the presenter thread to pass to the renderer
	std::mutex m_picture_mutex;
	std::unique_ptr<pixel_image> m_new_picture;

	// Plugins, and the processes of those that played a file, which stay for the next files until
	// they are idle for a while
	struct plugin_slot {
		std::unique_ptr<plugin_process> process;
		std::optional<std::chrono::steady_clock::time_point> idle_since; // while it runs with no file
	};
	std::vector<plugin_description> m_plugins;
	std::filesystem::path m_plugin_host;
	plugin_timeouts m_plugin_timeouts;
	std::map<std::filesystem::path, plugin_slot> m_plugin_processes;
	std::map<std::string, plugin_setting_values> m_plugin_settings; // by plugin ID
	std::unique_ptr<media_source> make_source(session& s, const std::string& handler);

	// The process the plugin plays files in, made with the user's settings for it the first time
	plugin_process& process_for(const plugin_description& plugin);

	// What plays, for visualizers to hear, and the visualizer the presenter thread shows. The UI
	// thread replaces the visualizer.
	std::unique_ptr<audio_tap> m_tap;
	std::wstring m_tap_name;
	mutable std::mutex m_visualizer_mutex;
	std::shared_ptr<plugin_visualizer> m_visualizer;
	std::string m_visualizer_id;
	std::shared_ptr<plugin_visualizer> current_visualizer() const;
};

}
