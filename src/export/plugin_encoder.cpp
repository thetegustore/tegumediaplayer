#include "export/plugin_encoder.hpp"

#include "export/error_text.hpp"
#include "util/utf8.hpp"

#include <tegu/message.h>

#include <algorithm>
#include <cstring>

namespace tegu {

namespace {

constexpr uint32_t ring_slots = 8;

// How long a wait for the plugin's process lasts before the cancel flag and the process are looked at
constexpr DWORD wait_ms = 100;

// Each export has a process of its own, whose ID the ring's name holds, so one number names them all
constexpr uint32_t ring_number = 0;

std::vector<uint8_t> encode_message(const export_format& format, const encode_request& request) {
	namespace f = msg::encode_field;
	message_writer m(msg::encode);
	m.add_text(f::format, format.format.id);
	m.add_int(f::quality, int64_t(request.quality));
	m.add_int(f::sample_rate, request.sample_rate);
	m.add_int(f::channels, int64_t(request.speakers.size()));
	for (tegu_speaker s : request.speakers)
		m.add_int(f::speaker, s);
	m.add_text(f::path, to_utf8(request.path.wstring()));
	for (const auto& [key, value] : request.metadata.tags) {
		m.begin_record(f::tag);
		m.add_text(msg::tag_field::key, key);
		m.add_text(msg::tag_field::value, value);
		m.end_record();
	}
	if (const std::optional<export_cover>& cover = request.metadata.cover) {
		m.begin_record(f::cover);
		m.add_bytes(msg::cover_picture_field::picture, cover->bytes);
		m.add_int(msg::cover_picture_field::width, cover->width);
		m.add_int(msg::cover_picture_field::height, cover->height);
		m.end_record();
	}
	return m.bytes();
}

std::string reason_of(const plugin_process::reply& reply) {
	return std::string(reinterpret_cast<const char*>(reply.payload.data()), reply.payload.size());
}

}

plugin_encoder::plugin_encoder(const export_format& format)
	: m_name(format.plugin.name), m_process(format.host_executable, format.plugin.path, plugin_timeouts{}) {}

plugin_encoder::~plugin_encoder() {
	if (m_process.running() && !m_done)
		m_process.send(plugin_command::close_encoder);
	m_process.stop();
}

std::unique_ptr<plugin_encoder> plugin_encoder::open(const export_format& format, const encode_request& request, std::string& error) {
	std::unique_ptr<plugin_encoder> encoder(new plugin_encoder(format));
	if (!encoder->start(format, request)) {
		error = encoder->m_error;
		return nullptr;
	}
	return encoder;
}

bool plugin_encoder::start(const export_format& format, const encode_request& request) {
	m_process.set_settings(format.settings);
	if (!m_process.start()) {
		m_error = error_text(str::plugin_process::cant_start, m_name);
		return false;
	}

	m_channels = int(request.speakers.size());
	auto slot_size = uint32_t(sizeof(encode_slot) + size_t(encode_slot_frames) * size_t(m_channels) * sizeof(float));
	m_ring = shared_ring::create(shared_name(m_process.process_id(), ring_number, L"encode"), ring_slots, slot_size);
	if (!m_ring) {
		m_error = to_utf8(ui_string(str::plugin_source::file_memory));
		return false;
	}

	encode_payload encode = {ring_number, ring_slots, slot_size, 0};
	std::vector<uint8_t> payload(sizeof(encode));
	std::memcpy(payload.data(), &encode, sizeof(encode));
	std::vector<uint8_t> message = encode_message(format, request);
	payload.insert(payload.end(), message.begin(), message.end());
	m_process.send(plugin_command::encode, payload.data(), uint32_t(payload.size()));

	// The messages the encoder posts as it opens don't change what the export does
	for (;;) {
		std::optional<plugin_process::reply> reply = m_process.wait_reply(nullptr, m_process.timeouts().open_ms);
		if (!reply) {
			bool crashed = !m_process.running();
			m_process.kill();
			m_error = error_text(crashed ? str::plugin_process::stopped : str::plugin_process::stopped_responding, m_name);
			return false;
		}
		if (reply->type == plugin_reply::message)
			continue;
		if (reply->type == plugin_reply::failed) {
			m_error = reason_of(*reply);
			return false;
		}
		if (reply->type == plugin_reply::encoding)
			return true;
		m_process.kill();
		m_error = error_text(str::plugin_process::bad_reply, m_name);
		return false;
	}
}

void plugin_encoder::take_reply(const plugin_process::reply& reply) {
	if (reply.type == plugin_reply::failed) {
		m_error = reason_of(reply);
		m_failed = true;
	} else if (reply.type == plugin_reply::encoded) {
		m_done = true;
	}
}

bool plugin_encoder::still_working() {
	while (std::optional<plugin_process::reply> reply = m_process.wait_reply(nullptr, 0))
		take_reply(*reply);
	if (m_failed)
		return false;
	if (!m_process.running()) {
		m_error = error_text(str::plugin_process::stopped, m_name);
		m_failed = true;
		return false;
	}
	if (m_process.missed_heartbeats()) {
		m_process.kill();
		m_error = error_text(str::plugin_process::stopped_responding, m_name);
		m_failed = true;
		return false;
	}
	return true;
}

void* plugin_encoder::free_slot(const std::atomic<bool>& cancel) {
	for (;;) {
		if (m_failed || cancel)
			return nullptr;
		if (WaitForSingleObject(m_ring->free_slots(), wait_ms) == WAIT_OBJECT_0)
			return m_ring->next_free();
		if (!still_working())
			return nullptr;
	}
}

bool plugin_encoder::write(const float* samples, size_t frames, const std::atomic<bool>& cancel) {
	auto channels = size_t(m_channels);
	for (size_t at = 0; at < frames;) {
		void* slot = free_slot(cancel);
		if (!slot)
			return false;
		auto count = uint32_t(std::min<size_t>(frames - at, encode_slot_frames));
		auto* header = static_cast<encode_slot*>(slot);
		*header = {count, 0, {}};
		std::memcpy(header + 1, samples + at * channels, size_t(count) * channels * sizeof(float));
		m_ring->publish();
		at += count;
	}
	return true;
}

bool plugin_encoder::finish(const std::atomic<bool>& cancel) {
	void* slot = free_slot(cancel);
	if (!slot)
		return false;
	*static_cast<encode_slot*>(slot) = {0, 1, {}};
	m_ring->publish();
	while (!m_done) {
		if (cancel || m_failed)
			return false;
		if (std::optional<plugin_process::reply> reply = m_process.wait_reply(nullptr, wait_ms))
			take_reply(*reply);
		else if (!still_working())
			return false;
	}
	return !m_failed;
}

}
