#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "plugins/plugin_process.hpp"
#include "plugins/plugin_protocol.hpp"
#include "plugins/shared_ring.hpp"
#include "plugins/shared_video_frames.hpp"

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

namespace tegu {

// A visualizer plugin, which draws pictures from the audio in the player's audio_tap in a process of
// its own. A thread of its own starts the process and opens the visualizer, so a slow or hung plugin
// never holds up the presenter thread.
//
// The presenter thread says what it wants with show() and hide(), and takes the pictures. The
// visualizer draws a picture only when the presenter thread took the last ones, so it draws no faster
// than the presenter thread shows them, and stops while the presenter thread takes none.
class plugin_visualizer {
public:
	// The tap is the one the player writes, by its name
	plugin_visualizer(std::filesystem::path host_executable, std::filesystem::path plugin, std::string name, plugin_timeouts timeouts, std::wstring tap_name);
	~plugin_visualizer();

	plugin_visualizer(const plugin_visualizer&) = delete;
	plugin_visualizer& operator=(const plugin_visualizer&) = delete;

	const std::filesystem::path& plugin() const { return m_process.plugin(); }

	// The value of each of the visualizer's settings in order, which it gets at once. Any thread may
	// set them.
	void set_settings(std::vector<std::string> values);

	// For the presenter thread: draw pictures of the size on the device, which opens the visualizer
	// when it isn't open yet, or opens it again for another device. A new size takes effect with a
	// later picture.
	void show(ID3D11Device* device, UINT width, UINT height);

	// For the presenter thread: draw no more, which closes the visualizer and forgets a failure, so the
	// next show() tries again. The process keeps running for the idle time of the timeouts.
	void hide();

	// For the presenter thread: a handle that is signaled while a picture waits, to wait on with
	// others, or null while the visualizer is closed. A wait that returns for it must be followed by
	// take_picture(), since it counts the picture as taken.
	HANDLE picture_ready();
	void picture_signaled();

	// For the presenter thread: copies the newest picture that waits into a GPU frame on the device of
	// show(), and drops older ones. Returns false when none waits or the copy failed.
	bool take_picture(AVFrame* frame);

	// Whether the visualizer failed, crashed or hung since it was last shown, and shows nothing. The
	// reason is for people to read.
	bool failed() const;
	std::wstring error() const;

	// Whether the process crashed or hung so often that the player doesn't use the visualizer again
	// until it starts again
	bool unusable() const { return m_process.unusable(); }

private:
	// What the presenter thread wants, which the worker thread carries out
	struct wanted {
		bool shown = false;
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		visual_size size = {};
	};

	// The ring of an open visualizer, which the presenter thread reads
	struct ring {
		std::unique_ptr<shared_ring> slots;
		DWORD process_id = 0; // names the textures
		uint32_t textures = 0;
		Microsoft::WRL::ComPtr<ID3D11Device> device; // the device the visualizer draws for
	};

	// The worker thread's
	void worker_main();
	void open_visualizer(const wanted& want);
	void close_visualizer();
	void fail(std::wstring reason);
	void lose(bool hung);

	plugin_process m_process;
	std::string m_name;
	std::wstring m_tap_name;

	std::thread m_worker;
	HANDLE m_wake = nullptr; // set when the presenter thread wants something new, or to quit
	HANDLE m_quit = nullptr; // set to quit

	mutable std::mutex m_mutex;
	wanted m_wanted;
	std::shared_ptr<ring> m_ring; // while the visualizer is open
	bool m_failed = false;
	std::wstring m_error;

	// The worker thread's own: the size the visualizer was last asked for, and when it closed
	visual_size m_sent_size = {};
	ULONGLONG m_closed_at = 0; // GetTickCount64(), 0 while the visualizer is open or the process stopped

	// The presenter thread's own: the ring it reads, the slots it took, and the frames of the
	// textures of each size
	std::shared_ptr<ring> m_reading;
	uint32_t m_signaled = 0;
	std::unique_ptr<shared_video_frames> m_frames;
	uint32_t m_frames_number = 0;
	visual_size m_frames_size = {};
};

}
