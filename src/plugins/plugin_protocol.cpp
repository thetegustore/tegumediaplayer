#include "plugins/plugin_protocol.hpp"

#include <cstring>

namespace tegu {

namespace {

// Rows start on this boundary in a slot
constexpr uint32_t row_alignment = 16;

// Larger than any message the protocol sends, and small enough that a broken process can't make the
// other side allocate much
constexpr uint32_t max_message_size = 16 * 1024 * 1024;

uint32_t aligned(uint32_t bytes) {
	return (bytes + row_alignment - 1) / row_alignment * row_alignment;
}

bool write_all(HANDLE pipe, const void* data, uint32_t size) {
	const auto* bytes = static_cast<const uint8_t*>(data);
	while (size > 0) {
		DWORD written = 0;
		if (!WriteFile(pipe, bytes, size, &written, nullptr))
			return false;
		bytes += written;
		size -= written;
	}
	return true;
}

bool read_all(HANDLE pipe, void* data, uint32_t size) {
	auto* bytes = static_cast<uint8_t*>(data);
	while (size > 0) {
		DWORD read = 0;
		if (!ReadFile(pipe, bytes, size, &read, nullptr) || read == 0)
			return false;
		bytes += read;
		size -= read;
	}
	return true;
}

}

video_layout layout_video(int width, int height, const video_format& format) {
	video_layout layout;
	if (width <= 0 || height <= 0 || format.gpu || !format.valid())
		return layout;
	auto w = uint32_t(width);
	auto h = uint32_t(height);

	// Frames that no real video reaches, which would also overflow the sizes
	constexpr uint64_t max_frame_bytes = 1u << 30;
	if (uint64_t(w) * h * 8 > max_frame_bytes)
		return layout;

	auto add_plane = [&](uint32_t row_bytes, uint32_t rows) {
		uint32_t i = layout.plane_count++;
		layout.offsets[i] = layout.size;
		layout.strides[i] = aligned(row_bytes);
		layout.rows[i] = rows;
		layout.size += layout.strides[i] * rows;
	};
	auto bytes = uint32_t(format.sample_bytes());
	switch (format.layout) {
	case TEGU_LAYOUT_BGRA:
	case TEGU_LAYOUT_X2BGR10:
		add_plane(w * 4, h);
		break;
	case TEGU_LAYOUT_PLANAR:
		add_plane(w * bytes, h);
		add_plane(format.chroma_width(w) * bytes, format.chroma_height(h));
		add_plane(format.chroma_width(w) * bytes, format.chroma_height(h));
		break;
	case TEGU_LAYOUT_SEMIPLANAR:
		add_plane(w * bytes, h);
		add_plane(format.chroma_width(w) * 2 * bytes, format.chroma_height(h));
		break;
	default:
		break;
	}
	return layout;
}

DXGI_FORMAT gpu_texture_format(const video_format& format) {
	if (!format.gpu || !format.valid())
		return DXGI_FORMAT_UNKNOWN;
	switch (format.layout) {
	case TEGU_LAYOUT_BGRA:
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	case TEGU_LAYOUT_X2BGR10:
		return DXGI_FORMAT_R10G10B10A2_UNORM;
	case TEGU_LAYOUT_SEMIPLANAR:
		return format.depth == 8 ? DXGI_FORMAT_NV12 : DXGI_FORMAT_P010;
	default:
		return DXGI_FORMAT_UNKNOWN;
	}
}

std::wstring shared_name(DWORD process_id, uint32_t file_number, const std::wstring& object) {
	return L"Local\\TeguMediaPlayer.Plugin." + std::to_wstring(process_id) + L"." + std::to_wstring(file_number) + L"." + object;
}

std::vector<uint8_t> pack_strings(const std::vector<std::string>& strings) {
	std::vector<uint8_t> payload;
	for (const std::string& s : strings) {
		auto size = uint32_t(s.size());
		const auto* size_bytes = reinterpret_cast<const uint8_t*>(&size);
		payload.insert(payload.end(), size_bytes, size_bytes + sizeof(size));
		payload.insert(payload.end(), s.begin(), s.end());
	}
	return payload;
}

std::optional<std::vector<std::string>> unpack_strings(std::span<const uint8_t> payload) {
	std::vector<std::string> strings;
	while (!payload.empty()) {
		uint32_t size = 0;
		if (payload.size() < sizeof(size))
			return std::nullopt;
		std::memcpy(&size, payload.data(), sizeof(size));
		payload = payload.subspan(sizeof(size));
		if (size > payload.size())
			return std::nullopt;
		strings.emplace_back(reinterpret_cast<const char*>(payload.data()), size);
		payload = payload.subspan(size);
	}
	return strings;
}

bool write_message(HANDLE pipe, uint32_t type, const void* payload, uint32_t size) {
	message_header header = {type, size};
	return write_all(pipe, &header, sizeof(header)) && (size == 0 || write_all(pipe, payload, size));
}

bool read_message(HANDLE pipe, uint32_t& type, std::vector<uint8_t>& payload) {
	message_header header;
	if (!read_all(pipe, &header, sizeof(header)) || header.size > max_message_size)
		return false;
	type = header.type;
	payload.resize(header.size);
	return header.size == 0 || read_all(pipe, payload.data(), header.size);
}

}
