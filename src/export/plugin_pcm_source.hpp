#pragma once

#include "export/pcm_source.hpp"
#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_media_info.hpp"
#include "plugins/plugin_process.hpp"
#include "plugins/shared_ring.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>

namespace tegu {

// The audio of a file a plugin plays, which the plugin makes in a process of its own, as fast as the
// export reads it. The player's own playback goes on in its process.
class plugin_pcm_source final : public pcm_source {
public:
	~plugin_pcm_source() override;

	// Opens the file's sub-track and audio track with the plugin, whose settings are the values in the
	// order of its declarations. Returns null when the plugin can't play the file or the file has no
	// audio, with the reason in the error.
	static std::unique_ptr<plugin_pcm_source> open(const std::filesystem::path& host_executable, const plugin_description& plugin, const std::vector<std::string>& settings,
		const std::wstring& path, int sub_track, int audio_track, std::string& error);

	format pcm_format() const override { return m_format; }
	double duration() const override { return m_duration; }
	const export_metadata& metadata() const override { return m_metadata; }
	bool read(float* out, size_t frames, size_t& read) override;
	std::string error() const override { return m_error; }

private:
	plugin_pcm_source(const std::filesystem::path& host_executable, const plugin_description& plugin);

	bool start(const std::vector<std::string>& settings, const std::wstring& path, int sub_track, int audio_track);
	void read_metadata(const std::wstring& path, int sub_track);

	// Takes the next audio slot into m_pending. Returns false at the end of the audio or after an error,
	// which sets m_error.
	bool take_slot();

	// Releases the video slots, which the plugin fills whether or not anyone looks at them
	void drain_video();

	std::string m_name;
	plugin_process m_process;
	plugin_file_messages m_messages;
	std::unique_ptr<shared_ring> m_audio;
	std::unique_ptr<shared_ring> m_video;
	HANDLE m_wake = nullptr; // never set, for the waits that take one
	HANDLE m_stop = nullptr;
	std::thread m_video_thread;
	int m_serial = 0; // of the audio slots that count

	format m_format;
	double m_duration = -1;
	export_metadata m_metadata;
	std::string m_error;

	std::vector<float> m_pending;
	size_t m_pending_start = 0; // in samples
	bool m_ended = false;
};

}
