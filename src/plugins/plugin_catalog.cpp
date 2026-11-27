#include "plugins/plugin_catalog.hpp"

#include "ui_strings.hpp"
#include "util/text_compare.hpp"
#include "util/utf8.hpp"

#include <tegu/abi.h>
#include <tegu/message.h>

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace tegu {

namespace {

// Takes the fields of a role that plays files. Returns false for a pattern outside the start of the
// file, which could never match, so it can only be a mistake.
bool read_plays_files(const record_reader& fields, plugin_description& plugin) {
	namespace f = msg::role_field;
	plugin.priority = int(std::clamp<int64_t>(fields.get_int(f::priority).value_or(0), INT32_MIN, INT32_MAX));
	plugin.fallback = fields.get_bool(f::fallback).value_or(false);
	fields.each(f::extension, value_type::text, [&](const field_view& extension) {
		if (!extension.value.empty())
			plugin.extensions.push_back(ascii_lowercase(record_reader::text_of(extension)));
	});
	bool valid = true;
	fields.each(f::pattern, value_type::record, [&](const field_view& field) {
		std::optional<record_reader> record = record_reader::parse(field.value);
		std::optional<int64_t> offset = record ? record->get_int(msg::pattern_field::offset) : std::nullopt;
		std::optional<std::span<const uint8_t>> pattern = record ? record->get_bytes(msg::pattern_field::bytes) : std::nullopt;
		if (!offset || !pattern || pattern->empty() || *offset < 0 || *offset > int64_t(file_header_size) || pattern->size() > file_header_size - size_t(*offset)) {
			valid = false;
			return;
		}
		plugin.patterns.push_back({uint32_t(*offset), std::string(pattern->begin(), pattern->end())});
	});
	return valid;
}

// Takes the formats of a role that encodes. A format without an ID, an extension or a quality is
// left out, since the export can't offer it.
void read_encodes(const record_reader& fields, plugin_description& plugin) {
	namespace f = msg::encoder_format_field;
	fields.each(msg::role_field::format, value_type::record, [&](const field_view& field) {
		std::optional<record_reader> record = record_reader::parse(field.value);
		if (!record)
			return;
		plugin_encoder_format format;
		format.id = record->get_text(f::id).value_or("");
		format.name = record->get_text(f::name).value_or(format.id);
		format.extension = record->get_text(f::extension).value_or("");
		record->each(f::quality, value_type::record, [&](const field_view& q) {
			std::optional<record_reader> quality = record_reader::parse(q.value);
			std::optional<int64_t> kind = quality ? quality->get_int(msg::quality_field::kind) : std::nullopt;
			std::optional<int64_t> value = quality ? quality->get_int(msg::quality_field::value) : std::nullopt;
			if (kind && value && *kind >= msg::bit_depth && *kind <= msg::lame_vbr)
				format.qualities.push_back({msg::quality_kind(*kind), int(std::clamp<int64_t>(*value, INT32_MIN, INT32_MAX))});
		});
		format.default_quality = size_t(std::clamp<int64_t>(record->get_int(f::default_quality).value_or(0), 0, std::max<int64_t>(int64_t(format.qualities.size()) - 1, 0)));
		record->each(f::sample_rate, value_type::integer, [&](const field_view& rate) {
			int64_t hz = record_reader::int_of(rate).value_or(0);
			if (hz > 0 && hz <= 1'000'000)
				format.sample_rates.push_back(int(hz));
		});
		format.max_channels = int(std::clamp<int64_t>(record->get_int(f::max_channels).value_or(8), 1, 64));
		format.holds_tags = record->get_bool(f::holds_tags).value_or(false);
		format.holds_cover = record->get_bool(f::holds_cover).value_or(false);
		if (!format.id.empty() && !format.extension.empty() && !format.qualities.empty())
			plugin.encoder_formats.push_back(std::move(format));
	});
}

}

std::optional<plugin_description> parse_plugin_info(std::span<const uint8_t> section, std::string& error) {
	plugin_description plugin;
	bool named = false;
	constexpr size_t info_alignment = tegu_info_alignment;
	while (section.size() >= info_alignment) {
		// A message's first word is never zero, since no message type is 0
		if (std::all_of(section.begin(), section.begin() + info_alignment, [](uint8_t b) { return b == 0; })) {
			section = section.subspan(info_alignment);
			continue;
		}
		std::optional<message_reader> m = message_reader::parse(section);
		if (!m) {
			error = to_utf8(ui_string(str::plugin_catalog::damaged_info));
			return std::nullopt;
		}
		std::span<const uint8_t> bytes = section.first(message_header_size + m->fields.bytes().size());
		section = section.subspan(std::min(section.size(), (bytes.size() + info_alignment - 1) / info_alignment * info_alignment));

		switch (m->type) {
		case msg::plugin_info:
			plugin.name = m->fields.get_text(msg::plugin_info_field::name).value_or("");
			plugin.version = m->fields.get_text(msg::plugin_info_field::version).value_or("");
			named = true;
			break;
		case msg::role: {
			std::optional<int64_t> kind = m->fields.get_int(msg::role_field::kind);
			if (!kind)
				break;
			if (*kind == msg::plays_files && !read_plays_files(m->fields, plugin)) {
				error = to_utf8(ui_string(str::plugin_catalog::pattern_outside_header));
				return std::nullopt;
			}
			if (*kind == msg::encodes)
				read_encodes(m->fields, plugin);
			plugin.roles.push_back(*kind);
			break;
		}
		case msg::settings_info: {
			std::optional<plugin_settings_layout> layout = parse_plugin_settings(bytes, error);
			if (!layout)
				return std::nullopt;
			plugin.settings = std::move(*layout);
			break;
		}
		default:
			break;
		}
	}
	if (!named || plugin.name.empty()) {
		error = to_utf8(ui_string(named ? str::plugin_catalog::no_name : str::plugin_catalog::no_info));
		return std::nullopt;
	}
	return plugin;
}

std::optional<plugin_description> read_plugin(const std::filesystem::path& path, std::string& error) {
	// Mapping the file as an image resource lays its sections out in memory without resolving its
	// imports or running its code
	HMODULE handle = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	if (!handle) {
		error = to_utf8(ui_string(str::plugin_catalog::not_a_dll));
		return std::nullopt;
	}

	// The low bits of the handle mark how the file was mapped
	const auto* base = reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(handle) & ~uintptr_t(3));
	const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
	const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
	std::optional<plugin_description> plugin;
	if (nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC) {
		error = to_utf8(ui_string(str::plugin_catalog::not_64_bit));
	} else {
		DWORD image_size = nt->OptionalHeader.SizeOfImage;
		const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
		error = to_utf8(ui_string(str::plugin_catalog::no_info));
		for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++, section++) {
			if (std::strncmp(reinterpret_cast<const char*>(section->Name), TEGU_INFO_SECTION, IMAGE_SIZEOF_SHORT_NAME) == 0 && section->VirtualAddress < image_size) {
				plugin = parse_plugin_info({base + section->VirtualAddress, std::min<size_t>(section->Misc.VirtualSize, image_size - section->VirtualAddress)}, error);
				break;
			}
		}
	}
	FreeLibrary(handle);
	if (plugin)
		plugin->path = path;
	return plugin;
}

std::vector<plugin_description> find_plugins(const std::filesystem::path& folder) {
	std::vector<plugin_description> plugins;
	std::error_code ec;
	for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
		std::filesystem::path file = entry.path();
		if (entry.is_directory(ec))
			file = file / (file.filename().wstring() + L".dll");
		else if (!entry.is_regular_file(ec) || _wcsicmp(file.extension().c_str(), L".dll") != 0)
			continue;
		std::string error;
		if (std::optional<plugin_description> plugin = read_plugin(file, error))
			plugins.push_back(std::move(*plugin));
	}

	// The same order on every start, whatever order the folder lists the files in
	std::sort(plugins.begin(), plugins.end(), [](const plugin_description& a, const plugin_description& b) {
		return a.priority != b.priority ? a.priority > b.priority : a.name < b.name;
	});
	return plugins;
}

std::vector<uint8_t> read_file_header(const std::filesystem::path& file) {
	std::vector<uint8_t> header(file_header_size);
	HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	DWORD read = 0;
	if (handle == INVALID_HANDLE_VALUE || !ReadFile(handle, header.data(), DWORD(header.size()), &read, nullptr))
		read = 0;
	if (handle != INVALID_HANDLE_VALUE)
		CloseHandle(handle);
	header.resize(read);
	return header;
}

bool plugin_claims(const plugin_description& plugin, const std::filesystem::path& file, std::span<const uint8_t> header) {
	if (plugin.fallback)
		return true;
	for (const plugin_pattern& pattern : plugin.patterns) {
		if (pattern.file_offset + pattern.bytes.size() <= header.size() && std::memcmp(header.data() + pattern.file_offset, pattern.bytes.data(), pattern.bytes.size()) == 0)
			return true;
	}
	std::string extension = file_extension(file);
	return !extension.empty() && std::find(plugin.extensions.begin(), plugin.extensions.end(), extension) != plugin.extensions.end();
}

std::string file_extension(const std::filesystem::path& file) {
	std::string extension = to_utf8(file.extension().wstring());
	return extension.empty() ? extension : ascii_lowercase(extension.substr(1));
}

}
