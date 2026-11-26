#pragma once

#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_settings.hpp"

#include <tegu/abi.h>
#include <tegu/message.h>

#include <windows.h>
#include <d3d11.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tegu::test {

// A plugin DLL loaded into the test's own process through the plugin interface, as the plugin process
// loads it, for tests that call a plugin's functions themselves
class plugin_dll {
public:
	explicit plugin_dll(const std::filesystem::path& path) {
		std::string reason;
		if (std::optional<plugin_description> description = read_plugin(path, reason))
			m_settings = description->settings.settings;
		m_module = LoadLibraryW(path.c_str());
		auto load = m_module ? reinterpret_cast<tegu_load_function>(GetProcAddress(m_module, TEGU_LOAD_ENTRY_POINT)) : nullptr;
		if (!load)
			return;
		message_writer hello(msg::hello);
		hello.add_pointer(msg::hello_field::post, reinterpret_cast<const void*>(&plugin_dll::post));
		const std::vector<uint8_t>& bytes = hello.bytes();
		uint32_t size = 0;
		const uint8_t* reply = load(bytes.data(), uint32_t(bytes.size()), &size);
		std::optional<message_reader> m = reply ? message_reader::parse({reply, size}) : std::nullopt;
		if (!m || m->type != msg::plugin_hello)
			return;
		namespace f = msg::plugin_hello_field;
		m_open_visualizer = reinterpret_cast<tegu_open_function>(m->fields.get_pointer(f::open_visualizer));
		m_close_visualizer = reinterpret_cast<tegu_close_function>(m->fields.get_pointer(f::close_visualizer));
		m_render = reinterpret_cast<tegu_render_function>(m->fields.get_pointer(f::render));
		m_message = reinterpret_cast<tegu_message_function>(m->fields.get_pointer(f::message));
	}

	~plugin_dll() {
		if (m_module)
			FreeLibrary(m_module);
	}

	plugin_dll(const plugin_dll&) = delete;
	plugin_dll& operator=(const plugin_dll&) = delete;

	bool visualizes() const { return m_open_visualizer && m_close_visualizer && m_render && m_message; }

	// Gives the plugin the values, by setting ID, as the player does when the user changes them
	void set_settings(const plugin_setting_values& values) {
		std::vector<uint8_t> message = settings_message(m_settings, setting_values(m_settings, values));
		m_message(nullptr, message.data(), uint32_t(message.size()));
	}

	// Null after the plugin posted why, which error() gives
	void* open_visualizer(ID3D11Device* device) {
		message_writer request(msg::visualize);
		request.add_pointer(msg::visualize_field::d3d11_device, device);
		const std::vector<uint8_t>& bytes = request.bytes();
		return m_open_visualizer(this, bytes.data(), uint32_t(bytes.size()));
	}

	int render(void* visualizer, const tegu_visualizer_frame& frame) { return m_render(visualizer, &frame); }
	void close_visualizer(void* visualizer) { m_close_visualizer(visualizer); }

	// The text of the last error message the plugin posted
	const std::string& error() const { return m_error; }

private:
	static void post(void* host, const uint8_t* bytes, uint32_t size) {
		std::optional<message_reader> m = message_reader::parse({bytes, size});
		if (m && m->type == msg::error)
			static_cast<plugin_dll*>(host)->m_error = m->fields.get_text(msg::error_field::text).value_or("");
	}

	HMODULE m_module = nullptr;
	std::vector<plugin_setting> m_settings;
	tegu_open_function m_open_visualizer = nullptr;
	tegu_close_function m_close_visualizer = nullptr;
	tegu_render_function m_render = nullptr;
	tegu_message_function m_message = nullptr;
	std::string m_error;
};

}
