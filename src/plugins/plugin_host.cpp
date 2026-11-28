// The plugin process: it loads one plugin DLL, opens the files the player asks for, and fills the
// shared rings with their audio and video. A visualizer draws its pictures into a ring of its own,
// and an encoder reads an export's samples from the player's ring.
// One worker thread makes every call into the plugin, and sends heartbeats between them.

#include "plugins/plugin_host.hpp"

#include "player/clock.hpp"
#include "plugins/audio_tap.hpp"
#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_media_info.hpp"
#include "plugins/plugin_protocol.hpp"
#include "plugins/shared_ring.hpp"
#include "plugins/shared_texture.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"
#include "video/d3d11_device.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace tegu {

namespace {

constexpr DWORD heartbeat_ms = 1000;

// The rings for each file
constexpr uint32_t audio_slots = 8;
constexpr uint32_t audio_slot_frames = 4096;
constexpr int max_channels = 32;

// A visualizer draws the next picture while the player shows the last one. It has a texture more
// than slots, since the player keeps the picture it shows locked until the next one comes.
constexpr uint32_t visual_slots = 2;
constexpr uint32_t visual_textures = visual_slots + 1;

// The audio a visualizer gets with each picture: this many seconds, and no fewer frames than the
// minimum
constexpr double visual_audio_seconds = 0.05;
constexpr uint32_t visual_audio_min_frames = 2048;

// The sample rate a visualizer hears silence at before anything played
constexpr int silent_sample_rate = 48000;

// A picture shows about this long after it is drawn, when the player takes it at a refresh of its
// window, so it gets the audio that plays then
constexpr double visual_latency = 0.03;

// Time a visualizer's clock moves on at most from one picture to the next, so a pause, while the
// player takes no pictures, doesn't count
constexpr double longest_visual_step = 0.1;

// The largest picture a visualizer draws, in pixels on each side
constexpr uint32_t max_visual_side = 16384;

struct command {
	plugin_command type;
	std::vector<uint8_t> payload;
};

// A stream's times as the player gets them. They rise on where the plugin's go back at a loop.
struct stream_timeline {
	double offset = 0;     // added to the plugin's times
	double last_end = NAN; // in the plugin's times

	void reset() { *this = {}; }

	// The time for the player, which marks the slot when the plugin's times went back
	double place(double time, double duration, loop_marker& loop) {
		loop = {};
		if (!std::isnan(last_end) && time < last_end - 0.005) {
			loop = {1, 0, time, last_end};
			offset += last_end - time;
		}
		last_end = time + duration;
		return time + offset;
	}
};

class host {
public:
	host(HANDLE from_player, HANDLE to_player) : m_from_player(from_player), m_to_player(to_player) {
		m_command_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	}

	~host() {
		close_file();
		close_visualizer();
		close_encoder();
		if (m_reader.joinable())
			m_reader.join();
		CloseHandle(m_command_event);
	}

	// Loads the plugin and exchanges hello messages with it. When it can't play files or has no
	// visualizer, every open of the one it lacks fails with the reason.
	void load(const std::wstring& path) {
		// The DLLs the plugin depends on load from its own folder first, then from the player's and the
		// system's. That search takes a full path.
		std::error_code no_path;
		std::filesystem::path full = std::filesystem::absolute(path, no_path);
		HMODULE module = LoadLibraryExW(full.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
		auto load = module ? reinterpret_cast<tegu_load_function>(GetProcAddress(module, TEGU_LOAD_ENTRY_POINT)) : nullptr;
		m_load_error = to_utf8(ui_string(module ? str::plugin_host::missing_functions : str::plugin_host::cant_load));
		if (!load)
			return;

		// The player handles every message a plugin posts about what it opened
		message_writer hello(msg::hello);
		for (msg::type type : {msg::media, msg::error, msg::info, msg::cover, msg::chapter, msg::audio_track, msg::sub_track, msg::duration, msg::frame_info, msg::statistics})
			hello.add_int(msg::hello_field::handles, type);
		hello.add_pointer(msg::hello_field::post, reinterpret_cast<const void*>(&host::post));
		const std::vector<uint8_t>& hello_bytes = hello.bytes();
		uint32_t reply_size = 0;
		const uint8_t* reply = load(hello_bytes.data(), uint32_t(hello_bytes.size()), &reply_size);
		std::optional<message_reader> m = reply ? message_reader::parse({reply, reply_size}) : std::nullopt;
		if (!m || m->type != msg::plugin_hello)
			return;

		namespace f = msg::plugin_hello_field;
		const record_reader& fields = m->fields;
		auto function = [&](uint16_t id, auto& out) { out = reinterpret_cast<std::remove_reference_t<decltype(out)>>(fields.get_pointer(id)); };
		function(f::open, m_functions.open);
		function(f::close, m_functions.close);
		function(f::read_audio, m_functions.read_audio);
		function(f::read_video, m_functions.read_video);
		function(f::seek, m_functions.seek);
		function(f::message, m_functions.message);
		function(f::open_visualizer, m_functions.open_visualizer);
		function(f::close_visualizer, m_functions.close_visualizer);
		function(f::render, m_functions.render);
		function(f::open_encoder, m_functions.open_encoder);
		function(f::encode, m_functions.encode);
		function(f::close_encoder, m_functions.close_encoder);
		fields.each(f::handles, value_type::integer, [&](const field_view& type) { m_functions.handles.push_back(record_reader::int_of(type).value_or(0)); });

		// The settings' values come as text from the player, and go to the plugin in their own types
		std::string error;
		if (std::optional<plugin_description> description = read_plugin(path, error))
			m_settings = std::move(description->settings.settings);
	}

	int run() {
		m_reader = std::thread([this] { read_main(); });
		ULONGLONG last_heartbeat = 0;
		for (;;) {
			ULONGLONG now = GetTickCount64();
			if (now - last_heartbeat >= heartbeat_ms) {
				write_message(m_to_player, uint32_t(plugin_reply::heartbeat), nullptr, 0);
				last_heartbeat = now;
			}

			// A wait that returns for a ring's semaphore gives this thread the ring's next free slot, or
			// for an export's ring its next filled one
			HANDLE handles[5] = {m_command_event};
			int count = 1;
			int audio_index = -1, video_index = -1, visual_index = -1, encode_index = -1;
			if (m_audio && !m_audio_ended) {
				audio_index = count;
				handles[count++] = m_audio->free_slots();
			}
			if (m_video && !m_video_ended) {
				video_index = count;
				handles[count++] = m_video->free_slots();
			}
			if (m_visualizer) {
				visual_index = count;
				handles[count++] = m_visual_ring->free_slots();
			}
			if (m_encoder) {
				encode_index = count;
				handles[count++] = m_encode_ring->filled_slots();
			}
			DWORD result = WaitForMultipleObjects(DWORD(count), handles, FALSE, heartbeat_ms);
			if (result == WAIT_OBJECT_0) {
				if (!run_commands())
					return 0;
			} else if (audio_index >= 0 && result == WAIT_OBJECT_0 + DWORD(audio_index)) {
				fill_audio();
			} else if (video_index >= 0 && result == WAIT_OBJECT_0 + DWORD(video_index)) {
				fill_video();
			} else if (visual_index >= 0 && result == WAIT_OBJECT_0 + DWORD(visual_index)) {
				draw_visual();
			} else if (encode_index >= 0 && result == WAIT_OBJECT_0 + DWORD(encode_index)) {
				encode_slot_samples();
			}
		}
	}

private:
	void read_main() {
		for (;;) {
			command c;
			uint32_t type = 0;
			bool read = read_message(m_from_player, type, c.payload);
			c.type = read ? plugin_command(type) : plugin_command::quit;
			bool last = c.type == plugin_command::quit;
			std::lock_guard lock(m_mutex);
			m_commands.push_back(std::move(c));
			SetEvent(m_command_event);
			if (last)
				return;
		}
	}

	// Returns false to quit
	bool run_commands() {
		for (;;) {
			command c;
			{
				std::lock_guard lock(m_mutex);
				if (m_commands.empty()) {
					ResetEvent(m_command_event);
					return true;
				}
				c = std::move(m_commands.front());
				m_commands.pop_front();
			}
			switch (c.type) {
			case plugin_command::open:
				if (c.payload.size() >= sizeof(open_payload)) {
					open_payload open;
					std::memcpy(&open, c.payload.data(), sizeof(open));
					close_file(); // the plugin may still use the device until then
					if (!m_visualizer)
						use_adapter(open.has_adapter ? &open.adapter : nullptr);
					open_file(std::string(c.payload.begin() + sizeof(open), c.payload.end()), open.sub_track, open.repeat != 0);
				} else {
					fail(to_utf8(ui_string(str::plugin_host::unknown_request)));
				}
				break;
			case plugin_command::seek:
				if (m_file && c.payload.size() == sizeof(seek_payload)) {
					seek_payload seek;
					std::memcpy(&seek, c.payload.data(), sizeof(seek));
					if (m_functions.handles_message(msg::seek_mode)) {
						message_writer mode(msg::seek_mode);
						mode.add_bool(msg::seek_mode_field::fast, seek.fast != 0);
						send(m_file, mode);
					}
					m_functions.seek(m_file, seek.seconds);
					m_audio_serial = seek.audio_serial;
					m_video_serial = seek.video_serial;
					m_audio_time.reset();
					m_video_time.reset();
					m_block_frames = 0;
					m_audio_ended = !m_audio;
					m_video_ended = !m_video;
				}
				break;
			case plugin_command::select_audio_track:
				if (m_file && m_functions.handles_message(msg::select_audio_track) && c.payload.size() == sizeof(track_payload)) {
					track_payload track;
					std::memcpy(&track, c.payload.data(), sizeof(track));
					message_writer select(msg::select_audio_track);
					select.add_int(msg::select_audio_track_field::index, track.index);
					send(m_file, select);
					m_audio_serial = track.audio_serial;
					m_audio_time.reset();
					m_block_frames = 0;
					m_audio_ended = !m_audio;
				}
				break;
			case plugin_command::set_repeat:
				if (m_file && m_functions.handles_message(msg::repeat) && c.payload.size() == sizeof(int32_t)) {
					int32_t on = 0;
					std::memcpy(&on, c.payload.data(), sizeof(on));
					message_writer repeat(msg::repeat);
					repeat.add_bool(msg::repeat_field::on, on != 0);
					send(m_file, repeat);
				}
				break;
			case plugin_command::set_settings:
				if (std::optional<std::vector<std::string>> values = unpack_strings(c.payload); values && values->size() == m_settings.size() && m_functions.handles_message(msg::settings)) {
					std::vector<uint8_t> settings = settings_message(m_settings, *values);
					m_functions.message(nullptr, settings.data(), uint32_t(settings.size()));
				}
				break;
			case plugin_command::close:
				close_file();
				break;
			case plugin_command::visualize:
				if (c.payload.size() >= sizeof(visualize_payload)) {
					visualize_payload visualize;
					std::memcpy(&visualize, c.payload.data(), sizeof(visualize));
					close_visualizer(); // the visualizer may still use the device until then
					if (!m_file)
						use_adapter(&visualize.adapter);
					open_visualizer(std::string(c.payload.begin() + sizeof(visualize), c.payload.end()), visualize.size);
				} else {
					std::string reason = to_utf8(ui_string(str::plugin_host::unknown_request));
					write_message(m_to_player, uint32_t(plugin_reply::failed), reason.data(), uint32_t(reason.size()));
				}
				break;
			case plugin_command::resize_visualizer:
				if (c.payload.size() == sizeof(visual_size))
					std::memcpy(&m_wanted_visual_size, c.payload.data(), sizeof(visual_size));
				break;
			case plugin_command::close_visualizer:
				close_visualizer();
				break;
			case plugin_command::encode:
				if (c.payload.size() >= sizeof(encode_payload)) {
					encode_payload encode;
					std::memcpy(&encode, c.payload.data(), sizeof(encode));
					open_encoder(encode, std::span<const uint8_t>(c.payload).subspan(sizeof(encode)));
				} else {
					std::string reason = to_utf8(ui_string(str::plugin_host::unknown_request));
					write_message(m_to_player, uint32_t(plugin_reply::failed), reason.data(), uint32_t(reason.size()));
				}
				break;
			case plugin_command::close_encoder:
				close_encoder();
				break;
			case plugin_command::quit:
				return false;
			}
		}
	}

	// Makes a device on the player's adapter, or on none when the player has no device, for plugins
	// that draw on the GPU. A device that still works on the same adapter stays for what opens next.
	// The device changes only while neither a file nor a visualizer is open.
	void use_adapter(const LUID* luid) {
		if (!luid) {
			m_device.Reset();
			return;
		}
		bool same_adapter = m_device_luid.LowPart == luid->LowPart && m_device_luid.HighPart == luid->HighPart;
		if (m_device && same_adapter && m_device->GetDeviceRemovedReason() == S_OK)
			return;
		m_device.Reset();
		Microsoft::WRL::ComPtr<IDXGIAdapter> adapter = find_adapter(*luid);
		Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
		if (!adapter || !create_video_device(adapter.Get(), m_device, context))
			m_device.Reset();
		m_device_luid = *luid;
	}

	// The post function the plugin gets in the hello message. It passes each message on to the player
	// at once, and keeps what the plugin process itself needs of a file that opens.
	static void post(void* handle, const uint8_t* bytes, uint32_t size) {
		auto* target = static_cast<post_target*>(handle);
		host& h = *target->owner;

		std::optional<message_reader> m = message_reader::parse({bytes, size});

		// What the frames carry goes into the slots of the frames it applies to, so the player gets
		// it with them
		if (m && m->type == msg::frame_info && target->what == plugin_target::file) {
			h.m_frame_info = read_frame_info(m->fields);
			return;
		}
		if (h.m_opening && m) {
			if (m->type == msg::media && target->what == plugin_target::file)
				h.m_opening_media = read_plugin_media(m->fields);
			if (m->type == msg::error)
				h.m_opening_error = m->fields.get_text(msg::error_field::text).value_or("");
		}

		// An encoder's error is the reason its export fails, which goes in the failed reply
		if (m && m->type == msg::error && target->what == plugin_target::encoder) {
			h.m_encode_error = m->fields.get_text(msg::error_field::text).value_or("");
			return;
		}
		if (size > max_plugin_message_size)
			return;
		std::vector<uint8_t> payload(sizeof(uint32_t) + size);
		auto what = uint32_t(target->what);
		std::memcpy(payload.data(), &what, sizeof(what));
		std::memcpy(payload.data() + sizeof(what), bytes, size);
		write_message(h.m_to_player, uint32_t(plugin_reply::message), payload.data(), uint32_t(payload.size()));
	}

	// Sends a message to an open file or visualizer
	void send(void* state, message_writer& message) {
		const std::vector<uint8_t>& bytes = message.bytes();
		m_functions.message(state, bytes.data(), uint32_t(bytes.size()));
	}

	void open_file(const std::string& path, int sub_track, bool repeat) {
		close_file();
		if (!m_functions.plays_files()) {
			fail(m_load_error);
			return;
		}

		message_writer request(msg::open);
		request.add_text(msg::open_field::path, path);
		request.add_int(msg::open_field::sub_track, sub_track);
		if (m_device)
			request.add_pointer(msg::open_field::d3d11_device, m_device.Get());
		const std::vector<uint8_t>& request_bytes = request.bytes();
		m_opening = true;
		m_opening_media.reset();
		m_opening_error.clear();
		m_frame_info = {};
		m_file = m_functions.open(&m_file_target, request_bytes.data(), uint32_t(request_bytes.size()));
		m_opening = false;
		if (!m_file) {
			fail(m_opening_error.empty() ? to_utf8(ui_string(str::plugin_host::cant_open_file)) : m_opening_error);
			return;
		}
		if (!m_opening_media) {
			fail(to_utf8(ui_string(str::plugin_host::no_media)));
			return;
		}

		// A plugin that loops by itself hears of repeat before it reads anything, so it doesn't read
		// past its loop's end first
		if (repeat && m_functions.handles_message(msg::repeat)) {
			message_writer on(msg::repeat);
			on.add_bool(msg::repeat_field::on, true);
			send(m_file, on);
		}
		const plugin_media& media = *m_opening_media;

		bool has_audio = media.channels > 0;
		bool has_video = media.width > 0;
		video_layout layout = layout_video(media.width, media.height, media.format);
		DXGI_FORMAT texture_format = gpu_texture_format(media.format);
		bool gpu = texture_format != DXGI_FORMAT_UNKNOWN;
		if (has_audio && (media.channels > max_channels || media.sample_rate <= 0)) {
			fail(to_utf8(ui_string(str::plugin_host::audio_format)));
			return;
		}
		if (has_audio && media.speakers.empty() && !media.ambisonic.active()) {
			fail(to_utf8(format_ui_string(str::plugin_host::audio_speakers, media.channels)));
			return;
		}
		if (has_video && (media.height <= 0 || (!gpu && layout.size == 0))) {
			fail(to_utf8(ui_string(str::plugin_host::video_format)));
			return;
		}
		if (has_video && gpu && !m_device) {
			fail(to_utf8(ui_string(str::plugin_host::video_needs_gpu)));
			return;
		}
		if (!has_audio && !has_video) {
			fail(to_utf8(ui_string(str::plugin_host::no_audio_or_video)));
			return;
		}

		// Rings, named for this process and file
		m_file_number++;
		DWORD id = GetCurrentProcessId();
		uint32_t audio_slot_size = uint32_t(sizeof(audio_slot) + size_t(audio_slot_frames) * size_t(std::max(media.channels, 1)) * sizeof(float));
		uint32_t video_slot_size = uint32_t(sizeof(video_slot) + (gpu ? 0 : layout.size));
		if (has_audio)
			m_audio = shared_ring::create(shared_name(id, m_file_number, L"audio"), audio_slots, audio_slot_size);
		if (has_video)
			m_video = shared_ring::create(shared_name(id, m_file_number, L"video"), video_ring_slots, video_slot_size);
		if ((has_audio && !m_audio) || (has_video && !m_video)) {
			fail(to_utf8(ui_string(str::plugin_host::file_memory)));
			return;
		}

		// The textures for the frames that wait in the ring and those the player holds. Planar
		// textures have an even size, and the ones the plugin can't draw into bind as shader resources.
		bool planar_texture = media.format.layout == TEGU_LAYOUT_SEMIPLANAR;
		UINT texture_width = UINT(media.width + (planar_texture ? media.width & 1 : 0));
		UINT texture_height = UINT(media.height + (planar_texture ? media.height & 1 : 0));
		UINT bind_flags = D3D11_BIND_SHADER_RESOURCE | (planar_texture ? 0 : D3D11_BIND_RENDER_TARGET);
		for (uint32_t i = 0; has_video && gpu && i < video_textures; i++) {
			auto texture = shared_texture::create(m_device.Get(), shared_name(id, m_file_number, L"frame" + std::to_wstring(i)), texture_width, texture_height, texture_format, bind_flags);
			if (!texture) {
				fail(to_utf8(ui_string(str::plugin_host::video_textures)));
				return;
			}
			m_textures.push_back(std::move(texture));
		}
		m_next_texture = 0;
		m_media = media;
		m_layout = layout;
		m_audio_serial = m_video_serial = 0;
		m_audio_time.reset();
		m_video_time.reset();
		m_block_frames = 0;
		m_audio_ended = !has_audio;
		m_video_ended = !has_video;

		// The plugin's messages about the file went to the player before this
		opened_payload opened = {m_functions.handles_message(msg::repeat) ? 1u : 0u, m_functions.handles_message(msg::select_audio_track) ? 1u : 0u, m_file_number, audio_slots, audio_slot_size,
			video_ring_slots, video_slot_size, uint32_t(m_textures.size()), m_functions.handles_message(msg::seek_mode) ? 1u : 0u};
		write_message(m_to_player, uint32_t(plugin_reply::opened), &opened, sizeof(opened));
	}

	void fail(const std::string& reason) {
		close_file();
		write_message(m_to_player, uint32_t(plugin_reply::failed), reason.data(), uint32_t(reason.size()));
	}

	void close_file() {
		if (m_file)
			m_functions.close(m_file);
		m_file = nullptr;
		m_audio.reset();
		m_video.reset();
		m_textures.clear();
	}

	// Opens the visualizer, which hears the audio in the player's tap of the name, and makes its ring
	// and its textures at the size
	void open_visualizer(const std::string& tap_name, visual_size size) {
		// A file open in this process stays open
		auto fail = [&](const std::string& reason) {
			close_visualizer();
			write_message(m_to_player, uint32_t(plugin_reply::failed), reason.data(), uint32_t(reason.size()));
		};
		if (!m_functions.visualizes()) {
			fail(m_load_error);
			return;
		}
		if (!m_device) {
			fail(to_utf8(ui_string(str::plugin_host::visualizer_needs_gpu)));
			return;
		}
		if (!valid_visual_size(size)) {
			fail(to_utf8(ui_string(str::plugin_host::visual_size)));
			return;
		}
		m_tap = audio_tap::open(from_utf8(tap_name));
		if (!m_tap) {
			fail(to_utf8(ui_string(str::plugin_host::cant_open_audio)));
			return;
		}

		message_writer request(msg::visualize);
		request.add_pointer(msg::visualize_field::d3d11_device, m_device.Get());
		const std::vector<uint8_t>& request_bytes = request.bytes();
		m_opening = true;
		m_opening_error.clear();
		m_visualizer = m_functions.open_visualizer(&m_visualizer_target, request_bytes.data(), uint32_t(request_bytes.size()));
		m_opening = false;
		if (!m_visualizer) {
			fail(m_opening_error.empty() ? to_utf8(ui_string(str::plugin_host::visualizer_cant_start)) : m_opening_error);
			return;
		}

		uint32_t ring_number = ++m_file_number;
		m_visual_ring = shared_ring::create(shared_name(GetCurrentProcessId(), ring_number, L"visual"), visual_slots, sizeof(visual_slot));
		m_wanted_visual_size = size;
		if (!m_visual_ring || !make_visual_textures()) {
			fail(to_utf8(ui_string(str::plugin_host::visualizer_memory)));
			return;
		}
		m_visual_time = 0;
		m_last_visual = NAN;
		visualizing_payload reply = {ring_number, visual_slots, visual_textures};
		write_message(m_to_player, uint32_t(plugin_reply::visualizing), &reply, sizeof(reply));
	}

	static bool valid_visual_size(visual_size size) {
		return size.width > 0 && size.height > 0 && size.width <= max_visual_side && size.height <= max_visual_side;
	}

	// The textures for the pictures that wait in the visualizer's ring and the one the player shows, at
	// the wanted size, under a new number
	bool make_visual_textures() {
		m_visual_textures.clear();
		m_visual_size = m_wanted_visual_size;
		m_visual_texture_number = ++m_file_number;
		m_next_visual_texture = 0;
		for (uint32_t i = 0; i < visual_textures; i++) {
			auto texture = shared_texture::create(m_device.Get(), shared_name(GetCurrentProcessId(), m_visual_texture_number, L"frame" + std::to_wstring(i)), m_visual_size.width,
				m_visual_size.height, DXGI_FORMAT_B8G8R8A8_UNORM);
			if (!texture)
				return false;
			m_visual_textures.push_back(std::move(texture));
		}
		return true;
	}

	void close_visualizer() {
		if (m_visualizer)
			m_functions.close_visualizer(m_visualizer);
		m_visualizer = nullptr;
		m_visual_ring.reset();
		m_visual_textures.clear();
		m_tap.reset();
	}

	// Draws the next picture into the visualizer ring's next slot, which this thread owns. A
	// visualizer that fails, or whose device stopped working, ends with a slot that says so.
	void draw_visual() {
		auto* slot = static_cast<visual_slot*>(m_visual_ring->next_free());
		*slot = {};
		bool drawn = valid_visual_size(m_wanted_visual_size);
		if (drawn && (m_wanted_visual_size.width != m_visual_size.width || m_wanted_visual_size.height != m_visual_size.height))
			drawn = make_visual_textures();

		// The visualizer's clock and the audio that plays as the picture shows
		double now = clock_time();
		if (!std::isnan(m_last_visual))
			m_visual_time += std::min(now - m_last_visual, longest_visual_step);
		m_last_visual = now;
		uint32_t sample_rate = m_tap->sample_rate();
		uint32_t frames = std::clamp(uint32_t((sample_rate ? sample_rate : silent_sample_rate) * visual_audio_seconds), visual_audio_min_frames, audio_tap::capacity);
		m_visual_samples.resize(size_t(frames) * audio_tap::channels);
		sample_rate = m_tap->read(now + visual_latency, m_visual_samples.data(), frames);
		if (sample_rate == 0)
			sample_rate = silent_sample_rate;

		shared_texture* target = drawn ? m_visual_textures[m_next_visual_texture].get() : nullptr;
		drawn = target && target->lock(texture_wait_ms);
		if (drawn) {
			tegu_visualizer_frame frame = {target->texture(), m_visual_size.width, m_visual_size.height, m_visual_time, m_visual_samples.data(), frames, int(sample_rate)};
			drawn = m_functions.render(m_visualizer, &frame) == TEGU_RESULT_OK;
			target->unlock();
		}
		if (!drawn || m_device->GetDeviceRemovedReason() != S_OK) {
			slot->end = 1;
			m_visual_ring->publish();
			m_functions.close_visualizer(m_visualizer);
			m_visualizer = nullptr; // the ring stays until the player closes the visualizer
			return;
		}
		slot->texture_number = m_visual_texture_number;
		slot->texture = m_next_visual_texture;
		slot->size = m_visual_size;
		m_next_visual_texture = (m_next_visual_texture + 1) % visual_textures;
		m_visual_ring->publish();
	}

	// Opens the encoder for the export the encode message asks for, which reads its samples from the
	// player's ring
	void open_encoder(const encode_payload& encode, std::span<const uint8_t> request) {
		auto fail = [&](const std::string& reason) {
			close_encoder();
			write_message(m_to_player, uint32_t(plugin_reply::failed), reason.data(), uint32_t(reason.size()));
		};
		close_encoder();
		if (!m_functions.encodes()) {
			fail(m_load_error);
			return;
		}
		m_encode_ring = shared_ring::open(shared_name(GetCurrentProcessId(), encode.ring_number, L"encode"), encode.slots, encode.slot_size);
		if (!m_encode_ring) {
			fail(to_utf8(ui_string(str::plugin_host::encode_memory)));
			return;
		}
		m_encode_error.clear();
		m_encoder = m_functions.open_encoder(&m_encoder_target, request.data(), uint32_t(request.size()));
		if (!m_encoder) {
			fail(m_encode_error.empty() ? to_utf8(ui_string(str::plugin_host::encoder_cant_start)) : m_encode_error);
			return;
		}
		write_message(m_to_player, uint32_t(plugin_reply::encoding), nullptr, 0);
	}

	// Encodes the samples of the ring's next filled slot, which this thread owns. The last slot
	// finishes the file, and the reply says how the export ended.
	void encode_slot_samples() {
		const auto* slot = static_cast<const encode_slot*>(m_encode_ring->next_filled());
		bool end = slot->end != 0;
		int result = end ? m_functions.encode(m_encoder, nullptr, 0) : m_functions.encode(m_encoder, reinterpret_cast<const float*>(slot + 1), slot->frames);
		m_encode_ring->release();
		if (result != TEGU_RESULT_OK) {
			std::string reason = m_encode_error.empty() ? to_utf8(ui_string(str::plugin_host::encoder_failed)) : m_encode_error;
			close_encoder();
			write_message(m_to_player, uint32_t(plugin_reply::failed), reason.data(), uint32_t(reason.size()));
			return;
		}
		if (end) {
			close_encoder();
			write_message(m_to_player, uint32_t(plugin_reply::encoded), nullptr, 0);
		}
	}

	void close_encoder() {
		if (m_encoder)
			m_functions.close_encoder(m_encoder);
		m_encoder = nullptr;
		m_encode_ring.reset();
	}

	// Locks the first texture from the index on that the player doesn't hold, and sets the index to
	// it. The player lets go of frames out of order, such as the frame on screen while paused, so a
	// texture the player holds is passed over. Only when it holds them all does this wait for the one
	// at the index. Null when that wait runs out.
	shared_texture* lock_free_texture(uint32_t& index) {
		uint32_t count = uint32_t(m_textures.size());
		for (uint32_t i = 0; i < count; i++) {
			uint32_t candidate = (index + i) % count;
			if (m_textures[candidate]->lock(0)) {
				index = candidate;
				return m_textures[candidate].get();
			}
		}
		return m_textures[index]->lock(texture_wait_ms) ? m_textures[index].get() : nullptr;
	}

	// Fills the audio ring's next slot, which this thread owns, from the plugin's current block
	void fill_audio() {
		auto* slot = static_cast<audio_slot*>(m_audio->next_free());
		*slot = {m_audio_serial};
		if (m_block_frames == 0) {
			tegu_audio_block block = {};
			if (m_functions.read_audio(m_file, &block) != TEGU_RESULT_OK || !block.samples) {
				slot->end = 1;
				m_audio_ended = true;
				m_audio->publish();
				return;
			}
			m_block = block;
			m_block_frames = block.frames;
			m_block_used = 0;
		}

		uint32_t channels = uint32_t(m_media.channels);
		uint32_t frames = std::min(m_block_frames - m_block_used, audio_slot_frames);
		slot->frames = frames;
		slot->channels = channels;
		slot->sample_rate = uint32_t(m_media.sample_rate);
		slot->time = m_audio_time.place(m_block.time + double(m_block_used) / m_media.sample_rate, double(frames) / m_media.sample_rate, slot->loop);
		std::memcpy(slot + 1, m_block.samples + size_t(m_block_used) * channels, size_t(frames) * channels * sizeof(float));
		m_block_used += frames;
		if (m_block_used >= m_block_frames)
			m_block_frames = 0;
		m_audio->publish();
	}

	// Fills the video ring's next slot, which this thread owns, with the plugin's next frame. A frame
	// on the GPU goes into the next texture, whose last frame the player took before it freed the
	// slot this one fills.
	void fill_video() {
		auto* slot = static_cast<video_slot*>(m_video->next_free());
		*slot = {m_video_serial};
		tegu_video_frame frame = {};
		uint32_t texture = m_next_texture;
		shared_texture* target = m_textures.empty() ? nullptr : lock_free_texture(texture);
		bool read = m_textures.empty() || target;
		if (read && target)
			frame.texture = target->texture();
		read = read && m_functions.read_video(m_file, &frame) == TEGU_RESULT_OK;
		if (target && frame.texture)
			target->unlock();

		// A device that stopped working shows nothing more, so the stream ends
		if (!read || (target && m_device->GetDeviceRemovedReason() != S_OK)) {
			slot->end = 1;
			m_video_ended = true;
			m_video->publish();
			return;
		}
		slot->time = m_video_time.place(frame.time, frame.duration, slot->loop);
		slot->duration = frame.duration;
		slot->info = m_frame_info;
		if (target) {
			slot->texture = texture;
			m_next_texture = (texture + 1) % uint32_t(m_textures.size());
			m_video->publish();
			return;
		}
		auto* pixels = reinterpret_cast<uint8_t*>(slot + 1);
		for (uint32_t p = 0; p < m_layout.plane_count; p++) {
			if (!frame.planes[p])
				continue;
			uint32_t row = std::min(m_layout.strides[p], frame.strides[p]);
			for (uint32_t y = 0; y < m_layout.rows[p]; y++)
				std::memcpy(pixels + m_layout.offsets[p] + size_t(y) * m_layout.strides[p], frame.planes[p] + size_t(y) * frame.strides[p], row);
		}
		m_video->publish();
	}

	// The plugin's functions and the message types it handles, from its hello message
	struct plugin_functions {
		tegu_open_function open = nullptr;
		tegu_close_function close = nullptr;
		tegu_read_audio_function read_audio = nullptr;
		tegu_read_video_function read_video = nullptr;
		tegu_seek_function seek = nullptr;
		tegu_message_function message = nullptr;
		tegu_open_function open_visualizer = nullptr;
		tegu_close_function close_visualizer = nullptr;
		tegu_render_function render = nullptr;
		tegu_open_function open_encoder = nullptr;
		tegu_encode_function encode = nullptr;
		tegu_close_function close_encoder = nullptr;
		std::vector<int64_t> handles;

		bool handles_message(msg::type type) const { return message && std::find(handles.begin(), handles.end(), int64_t(type)) != handles.end(); }
		bool plays_files() const { return open && close && read_audio && read_video && seek; }
		bool visualizes() const { return open_visualizer && close_visualizer && render; }
		bool encodes() const { return open_encoder && encode && close_encoder; }
	};

	// What the plugin's posts are about, which it passes back as their host
	struct post_target {
		host* owner;
		plugin_target what;
	};

	HANDLE m_from_player;
	HANDLE m_to_player;
	plugin_functions m_functions;
	std::string m_load_error;
	post_target m_file_target = {this, plugin_target::file};
	post_target m_visualizer_target = {this, plugin_target::visualizer};
	post_target m_encoder_target = {this, plugin_target::encoder};

	// While a file or a visualizer opens, what the plugin posted that this process needs
	bool m_opening = false;
	std::optional<plugin_media> m_opening_media;
	std::string m_opening_error;

	// The plugin's settings, to turn the player's text values into the settings message
	std::vector<plugin_setting> m_settings;

	// The device plugins draw frames on, on the player's adapter
	Microsoft::WRL::ComPtr<ID3D11Device> m_device;
	LUID m_device_luid = {};

	std::thread m_reader;
	std::mutex m_mutex;
	std::deque<command> m_commands;
	HANDLE m_command_event = nullptr; // set while commands wait

	// The open file
	void* m_file = nullptr;
	plugin_media m_media;
	video_layout m_layout;
	uint32_t m_file_number = 0;
	std::unique_ptr<shared_ring> m_audio;
	std::unique_ptr<shared_ring> m_video;
	std::vector<std::unique_ptr<shared_texture>> m_textures; // for frames on the GPU
	uint32_t m_next_texture = 0;
	frame_info_slot m_frame_info = {}; // what the plugin's frame_info messages said last
	int32_t m_audio_serial = 0;
	int32_t m_video_serial = 0;
	stream_timeline m_audio_time;
	stream_timeline m_video_time;
	bool m_audio_ended = true;
	bool m_video_ended = true;

	// The audio block the plugin gave last, which may fill more than one slot
	tegu_audio_block m_block = {};
	uint32_t m_block_frames = 0; // 0 when a new block is needed
	uint32_t m_block_used = 0;

	// The open encoder, the ring of its export's samples, and the reason its last call failed
	void* m_encoder = nullptr;
	std::unique_ptr<shared_ring> m_encode_ring;
	std::string m_encode_error;

	// The open visualizer, and the ring and textures it draws into at its size
	void* m_visualizer = nullptr;
	std::unique_ptr<audio_tap> m_tap;
	std::unique_ptr<shared_ring> m_visual_ring;
	std::vector<std::unique_ptr<shared_texture>> m_visual_textures;
	uint32_t m_visual_texture_number = 0;
	uint32_t m_next_visual_texture = 0;
	visual_size m_visual_size = {};
	visual_size m_wanted_visual_size = {}; // takes effect with the next picture
	double m_visual_time = 0;
	double m_last_visual = NAN; // clock_time() of the last picture
	std::vector<float> m_visual_samples;
};

}

int run_plugin_host(int argc, wchar_t** argv) {
	if (argc != 3)
		return 1;

	// A crashing plugin ends this process at once, with no window asking what to do
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

	auto from_player = reinterpret_cast<HANDLE>(uintptr_t(_wcstoui64(argv[0], nullptr, 10)));
	auto to_player = reinterpret_cast<HANDLE>(uintptr_t(_wcstoui64(argv[1], nullptr, 10)));
	host h(from_player, to_player);
	h.load(argv[2]);
	return h.run();
}

}
