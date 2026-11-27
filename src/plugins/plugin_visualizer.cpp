#include "plugins/plugin_visualizer.hpp"

#include "ui_strings.hpp"
#include "util/utf8.hpp"
#include "video/d3d11_device.hpp"

#include <cstring>

namespace tegu {

namespace {

// How often the worker thread looks at the process when nothing wakes it
constexpr DWORD check_ms = 250;

}

plugin_visualizer::plugin_visualizer(std::filesystem::path host_executable, std::filesystem::path plugin, std::string name, plugin_timeouts timeouts, std::wstring tap_name)
	: m_process(std::move(host_executable), std::move(plugin), timeouts), m_name(std::move(name)), m_tap_name(std::move(tap_name)) {
	m_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	m_quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	m_worker = std::thread([this] { worker_main(); });
}

plugin_visualizer::~plugin_visualizer() {
	SetEvent(m_quit);
	m_worker.join();
	CloseHandle(m_wake);
	CloseHandle(m_quit);
}

void plugin_visualizer::set_settings(std::vector<std::string> values) {
	m_process.set_settings(std::move(values));
}

void plugin_visualizer::show(ID3D11Device* device, UINT width, UINT height) {
	std::lock_guard lock(m_mutex);
	if (m_wanted.shown && m_wanted.device.Get() == device && m_wanted.size.width == width && m_wanted.size.height == height)
		return;
	m_wanted = {true, device, {width, height}};
	SetEvent(m_wake);
}

void plugin_visualizer::hide() {
	{
		std::lock_guard lock(m_mutex);
		m_failed = false;
		m_error.clear();
		if (m_wanted.shown) {
			m_wanted = {};
			SetEvent(m_wake);
		}
	}
	m_reading.reset();
	m_signaled = 0;
	m_frames.reset();
}

HANDLE plugin_visualizer::picture_ready() {
	{
		// The ring of a visualizer that closed stays readable while this thread holds it
		std::lock_guard lock(m_mutex);
		if (m_reading != m_ring) {
			m_reading = m_ring;
			m_signaled = 0;
			m_frames.reset();
		}
	}
	return m_reading ? m_reading->slots->filled_slots() : nullptr;
}

void plugin_visualizer::picture_signaled() {
	m_signaled++;
}

bool plugin_visualizer::take_picture(video_frame& frame) {
	if (!m_reading)
		return false;
	shared_ring& slots = *m_reading->slots;
	while (WaitForSingleObject(slots.filled_slots(), 0) == WAIT_OBJECT_0)
		m_signaled++;
	if (m_signaled == 0)
		return false;

	// Only the newest picture shows
	for (; m_signaled > 1; m_signaled--)
		slots.release();
	visual_slot slot;
	std::memcpy(&slot, slots.next_filled(), sizeof(slot));
	if (slot.end) {
		slots.release();
		m_signaled = 0;
		std::lock_guard lock(m_mutex);
		m_failed = true;
		m_error = format_ui_string(str::plugin_visualizer::stopped_drawing, from_utf8(m_name));
		return false;
	}

	// Each size has textures of its own
	if (!m_frames || m_frames_number != slot.texture_number || m_frames_size.width != slot.size.width || m_frames_size.height != slot.size.height) {
		m_frames = shared_video_frames::open(m_reading->device.Get(), m_reading->process_id, slot.texture_number, m_reading->textures);
		m_frames_number = slot.texture_number;
		m_frames_size = slot.size;
	}
	bool taken = m_frames && m_frames->take(slot.texture, int(slot.size.width), int(slot.size.height), frame);
	slots.release();
	m_signaled--;
	if (!taken)
		return false;
	frame.format = {TEGU_LAYOUT_BGRA, true};
	frame.pixel_aspect = 1;
	frame.color = {};
	frame.color.primaries = h273::primaries::bt709;
	frame.color.transfer = h273::transfer::srgb;
	frame.color.matrix = h273::matrix::rgb;
	frame.color.full_range = true;
	return true;
}

bool plugin_visualizer::failed() const {
	std::lock_guard lock(m_mutex);
	return m_failed;
}

std::wstring plugin_visualizer::error() const {
	std::lock_guard lock(m_mutex);
	return m_error;
}

void plugin_visualizer::worker_main() {
	for (;;) {
		HANDLE handles[] = {m_quit, m_wake};
		if (WaitForMultipleObjects(2, handles, FALSE, check_ms) == WAIT_OBJECT_0)
			break;
		wanted want;
		bool open = false;
		bool failed = false;
		{
			std::lock_guard lock(m_mutex);
			want = m_wanted;
			open = m_ring != nullptr;
			failed = m_failed;
		}

		// A crash or a hang ends the visualizer
		if (open && !m_process.running()) {
			lose(false);
			continue;
		}
		if (open && m_process.missed_heartbeats()) {
			lose(true);
			continue;
		}

		// Messages the open visualizer posts are dropped, so they don't pile up
		while (open && m_process.wait_reply(nullptr, 0))
			;

		if (open && (!want.shown || failed || want.device != m_ring->device)) {
			close_visualizer();
			open = false;
		}
		if (!open && want.shown && !failed && !m_process.unusable()) {
			open_visualizer(want);
			continue;
		}
		if (open && (want.size.width != m_sent_size.width || want.size.height != m_sent_size.height)) {
			m_process.send(plugin_command::resize_visualizer, &want.size, sizeof(want.size));
			m_sent_size = want.size;
		}

		// A process with nothing to draw stops after a while, and starts again for the next picture
		if (!open && m_closed_at && GetTickCount64() - m_closed_at >= m_process.timeouts().idle_ms) {
			m_process.stop();
			m_closed_at = 0;
		}
	}
	close_visualizer();
}

void plugin_visualizer::open_visualizer(const wanted& want) {
	if (!m_process.start()) {
		fail(format_ui_string(str::plugin_process::cant_start, from_utf8(m_name)));
		return;
	}

	// The visualizer draws on the same adapter as the player's device
	std::optional<LUID> adapter = adapter_luid(want.device.Get());
	if (!adapter) {
		fail(format_ui_string(str::plugin_visualizer::no_graphics_card, from_utf8(m_name)));
		return;
	}
	visualize_payload visualize = {*adapter, want.size};
	std::string tap = to_utf8(m_tap_name);
	std::vector<uint8_t> payload(sizeof(visualize));
	std::memcpy(payload.data(), &visualize, sizeof(visualize));
	payload.insert(payload.end(), tap.begin(), tap.end());
	m_process.send(plugin_command::visualize, payload.data(), uint32_t(payload.size()));

	// Messages the visualizer posts tell the player nothing it uses, and an error comes in the reply too
	std::optional<plugin_process::reply> reply;
	do
		reply = m_process.wait_reply(m_quit, m_process.timeouts().open_ms);
	while (reply && reply->type == plugin_reply::message);
	if (!reply) {
		if (WaitForSingleObject(m_quit, 0) != WAIT_OBJECT_0)
			lose(m_process.running());
		return;
	}
	if (reply->type == plugin_reply::failed) {
		fail(from_utf8(std::string_view(reinterpret_cast<const char*>(reply->payload.data()), reply->payload.size())));
		return;
	}
	visualizing_payload visualizing;
	if (reply->type != plugin_reply::visualizing || reply->payload.size() != sizeof(visualizing)) {
		m_process.kill();
		fail(format_ui_string(str::plugin_process::bad_reply, from_utf8(m_name)));
		return;
	}
	std::memcpy(&visualizing, reply->payload.data(), sizeof(visualizing));

	auto opened = std::make_shared<ring>();
	opened->process_id = m_process.process_id();
	opened->textures = visualizing.textures;
	opened->device = want.device;
	opened->slots = shared_ring::open(shared_name(opened->process_id, visualizing.ring_number, L"visual"), visualizing.slots, sizeof(visual_slot));
	if (!opened->slots) {
		m_process.send(plugin_command::close_visualizer);
		fail(format_ui_string(str::plugin_visualizer::memory, from_utf8(m_name)));
		return;
	}
	m_sent_size = want.size;
	m_closed_at = 0;
	std::lock_guard lock(m_mutex);
	m_ring = std::move(opened);
}

void plugin_visualizer::close_visualizer() {
	{
		std::lock_guard lock(m_mutex);
		if (!m_ring)
			return;
		m_ring.reset();
	}
	if (m_process.running())
		m_process.send(plugin_command::close_visualizer);
	m_closed_at = GetTickCount64();
}

// A process that still runs stops after the idle time
void plugin_visualizer::fail(std::wstring reason) {
	m_closed_at = m_process.running() ? GetTickCount64() : 0;
	std::lock_guard lock(m_mutex);
	m_failed = true;
	m_error = std::move(reason);
}

void plugin_visualizer::lose(bool hung) {
	if (hung)
		m_process.kill();
	m_process.count_failure();
	{
		std::lock_guard lock(m_mutex);
		m_ring.reset();
	}
	fail(format_ui_string(hung ? str::plugin_process::stopped_responding : str::plugin_process::stopped, from_utf8(m_name)));
}

}
