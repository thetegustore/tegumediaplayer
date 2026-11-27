#include "export/plugin_pcm_source.hpp"

#include "export/error_text.hpp"
#include "ui_strings.hpp"
#include "util/picture_bytes.hpp"
#include "util/text_compare.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace tegu {

namespace {

// How long a wait for audio lasts before the plugin's state is looked at
constexpr DWORD wait_ms = 100;

// The cover as the file formats take it, or nothing for a picture of a kind they don't
std::optional<export_cover> cover_of(const std::vector<uint8_t>& bytes) {
	if (bytes.empty())
		return std::nullopt;
	export_cover cover;
	constexpr uint8_t png[] = {0x89, 'P', 'N', 'G'};
	if (bytes.size() > sizeof(png) && std::equal(std::begin(png), std::end(png), bytes.begin()))
		cover.kind = export_cover::type::png;
	else if (bytes.size() > 2 && bytes[0] == 0xFF && bytes[1] == 0xD8)
		cover.kind = export_cover::type::jpeg;
	else
		return std::nullopt;

	// The Windows Imaging Component tells the size, and the thread has COM
	pixel_image picture = decode_picture(bytes, std::numeric_limits<int>::max());
	if (picture.empty())
		return std::nullopt;
	cover.bytes = bytes;
	cover.width = picture.width;
	cover.height = picture.height;
	return cover;
}

}

plugin_pcm_source::plugin_pcm_source(const std::filesystem::path& host_executable, const plugin_description& plugin)
	: m_name(plugin.name), m_process(host_executable, plugin.path, plugin_timeouts{}) {
	m_wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

plugin_pcm_source::~plugin_pcm_source() {
	SetEvent(m_stop);
	if (m_video_thread.joinable())
		m_video_thread.join();
	if (m_process.running())
		m_process.send(plugin_command::close);
	m_process.stop();
	CloseHandle(m_wake);
	CloseHandle(m_stop);
}

std::unique_ptr<plugin_pcm_source> plugin_pcm_source::open(const std::filesystem::path& host_executable, const plugin_description& plugin, const std::vector<std::string>& settings,
	const std::wstring& path, int sub_track, int audio_track, std::string& error) {
	std::unique_ptr<plugin_pcm_source> source(new plugin_pcm_source(host_executable, plugin));
	if (!source->start(settings, path, sub_track, audio_track)) {
		error = source->m_error;
		return nullptr;
	}
	return source;
}

bool plugin_pcm_source::start(const std::vector<std::string>& settings, const std::wstring& path, int sub_track, int audio_track) {
	m_process.set_settings(settings);
	if (!m_process.start()) {
		m_error = error_text(str::plugin_process::cant_start, m_name);
		return false;
	}

	// Without a device of the player's, the plugin makes its video frames in memory
	open_payload open = {LUID{}, 0, sub_track, 0};
	std::string utf8_path = to_utf8(path);
	std::vector<uint8_t> payload(sizeof(open));
	std::memcpy(payload.data(), &open, sizeof(open));
	payload.insert(payload.end(), utf8_path.begin(), utf8_path.end());
	m_process.send(plugin_command::open, payload.data(), uint32_t(payload.size()));

	std::optional<plugin_process::reply> reply = wait_for_open(m_process, m_wake, m_messages);
	if (!reply) {
		bool crashed = !m_process.running();
		m_process.kill();
		m_error = error_text(crashed ? str::plugin_process::stopped : str::plugin_process::stopped_responding, m_name);
		return false;
	}
	if (reply->type == plugin_reply::failed) {
		m_error = std::string(reinterpret_cast<const char*>(reply->payload.data()), reply->payload.size());
		return false;
	}
	opened_payload opened;
	if (reply->type != plugin_reply::opened || reply->payload.size() != sizeof(opened) || !m_messages.has_media()) {
		m_process.kill();
		m_error = error_text(str::plugin_process::bad_reply, m_name);
		return false;
	}
	std::memcpy(&opened, reply->payload.data(), sizeof(opened));

	const plugin_media& media = m_messages.media();
	if (media.channels <= 0 || media.sample_rate <= 0) {
		m_error = to_utf8(ui_string(str::audio_export::no_audio));
		return false;
	}
	DWORD id = m_process.process_id();
	m_audio = shared_ring::open(shared_name(id, opened.file_number, L"audio"), opened.audio_slots, opened.audio_slot_size);
	if (media.width > 0)
		m_video = shared_ring::open(shared_name(id, opened.file_number, L"video"), opened.video_slots, opened.video_slot_size);
	if (!m_audio || (media.width > 0 && !m_video)) {
		m_error = to_utf8(ui_string(str::plugin_source::file_memory));
		return false;
	}
	if (m_video)
		m_video_thread = std::thread([this] { drain_video(); });

	// A track other than the one the plugin opened starts where the plugin stands, and a seek to the
	// start brings the stream back to the track
	if (audio_track != media.audio_track && audio_track >= 0 && opened.selects_audio_tracks && audio_track < media.audio_track_count) {
		track_payload track = {audio_track, ++m_serial};
		m_process.send(plugin_command::select_audio_track, &track, sizeof(track));
		seek_payload seek = {0.0, m_serial, 1};
		m_process.send(plugin_command::seek, &seek, sizeof(seek));
	}

	m_format = {media.sample_rate, media.channels, media.speakers};
	m_duration = media.duration >= 0 ? media.duration : NAN;
	read_metadata(path, sub_track);
	return true;
}

void plugin_pcm_source::read_metadata(const std::wstring& path, int sub_track) {
	media_info info = m_messages.info(path, m_name, sub_track);
	for (const info_field& tag : info.tags) {
		std::string key = tag.key.empty() ? ascii_lowercase(to_utf8(tag.name)) : to_utf8(tag.key);
		std::string value = to_utf8(tag.value);
		if (!key.empty() && !value.empty())
			m_metadata.tags.emplace_back(std::move(key), std::move(value));
	}
	m_metadata.cover = cover_of(m_messages.cover_bytes(sub_track));
}

void plugin_pcm_source::drain_video() {
	for (;;) {
		HANDLE handles[] = {m_video->filled_slots(), m_stop};
		if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0)
			return;
		m_video->next_filled();
		m_video->release();
	}
}

bool plugin_pcm_source::take_slot() {
	for (;;) {
		if (m_ended)
			return false;
		if (WaitForSingleObject(m_audio->filled_slots(), wait_ms) != WAIT_OBJECT_0) {
			// Nothing came: is the plugin all right?
			while (m_process.wait_reply(nullptr, 0)) {
			}
			if (!m_process.running()) {
				m_error = error_text(str::plugin_process::stopped, m_name);
				return false;
			}
			if (m_process.missed_heartbeats()) {
				m_process.kill();
				m_error = error_text(str::plugin_process::stopped_responding, m_name);
				return false;
			}
			continue;
		}

		const auto* slot = static_cast<const audio_slot*>(m_audio->next_filled());
		if (slot->serial != m_serial) {
			m_audio->release(); // from before the seek
			continue;
		}
		if (slot->end) {
			m_audio->release();
			m_ended = true;
			return false;
		}

		// Each frame of the slot has the channels of the file, whatever the slot says
		const size_t channels = size_t(m_format.channels);
		const size_t slot_channels = slot->channels;
		const auto* samples = reinterpret_cast<const float*>(slot + 1);
		size_t old_size = m_pending.size();
		m_pending.resize(old_size + size_t(slot->frames) * channels, 0.0f);
		for (size_t frame = 0; frame < slot->frames; frame++) {
			std::memcpy(m_pending.data() + old_size + frame * channels, samples + frame * slot_channels, std::min(channels, slot_channels) * sizeof(float));
		}
		bool empty = slot->frames == 0;
		m_audio->release();
		if (!empty)
			return true;
	}
}

bool plugin_pcm_source::read(float* out, size_t frames, size_t& read) {
	read = 0;
	const size_t channels = size_t(m_format.channels);
	while (read < frames) {
		size_t available = (m_pending.size() - m_pending_start) / channels;
		if (available == 0) {
			m_pending.clear();
			m_pending_start = 0;
			if (!take_slot())
				return m_error.empty();
			continue;
		}
		size_t count = std::min(available, frames - read);
		std::memcpy(out + read * channels, m_pending.data() + m_pending_start, count * channels * sizeof(float));
		m_pending_start += count * channels;
		read += count;
	}
	return true;
}

}
