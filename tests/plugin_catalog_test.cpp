// Reading plugins' info from their DLL files without running them, and which files a plugin claims
//
//   plugin_catalog_test <folder holding tegu_test_plugin.dll> <folder holding tegu_test_fallback_plugin.dll>

#include "plugins/plugin_catalog.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <tegu/abi.h>
#include <tegu/message.h>

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string_view>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;
std::filesystem::path fallback_folder;

std::vector<uint8_t> bytes(std::string_view text) {
	return {text.begin(), text.end()};
}

plugin_description plugin(const char* name, std::vector<std::string> extensions, std::vector<plugin_pattern> patterns = {}) {
	plugin_description p;
	p.name = name;
	p.extensions = std::move(extensions);
	p.patterns = std::move(patterns);
	return p;
}

void reads_a_plugins_info() {
	std::string error;
	std::optional<plugin_description> p = read_plugin(plugin_folder / L"tegu_test_plugin.dll", error);
	CHECK(p.has_value());
	if (!p)
		return;
	CHECK(p->name == "Tegu test plugin");
	CHECK(p->version == "1.0");
	CHECK((p->roles == std::vector<int64_t>{msg::plays_files, msg::encodes}));
	CHECK((p->extensions == std::vector<std::string>{"tegutest", "tgt"}));
	CHECK(p->priority == 10);
	CHECK(p->patterns.size() == 1 && p->patterns[0].file_offset == 0 && p->patterns[0].bytes == "TEGUTEST");

	// The formats of its encoder role
	CHECK(p->encoder_formats.size() == 3);
	if (!p->encoder_formats.empty()) {
		const plugin_encoder_format& raw = p->encoder_formats[0];
		CHECK(raw.id == "teguraw" && raw.name == "Tegu raw" && raw.extension == "tgraw");
		CHECK(raw.qualities.size() == 1 && raw.qualities[0].kind == msg::bit_depth && raw.qualities[0].value == 32);
		CHECK(raw.default_quality == 0 && raw.sample_rates.empty() && raw.max_channels == 2 && !raw.holds_tags && !raw.holds_cover);
	}

	// Its settings, from the same section
	const std::vector<plugin_setting>& settings = p->settings.settings;
	CHECK(settings.size() == 9);
	if (settings.size() != 9)
		return;
	CHECK(settings[0].kind == msg::label && settings[0].label == "Settings for the tests");
	CHECK(settings[1].id == "green" && settings[1].kind == msg::number && settings[1].maximum == 255);
	CHECK(settings[5].kind == msg::group && settings[5].label == "Samples");
	CHECK(settings[7].id == "sample_folder" && settings[7].label == "Sample folder" && settings[7].kind == msg::folder);
	CHECK(settings[8].kind == msg::group_end);

	// Reading the info runs nothing, so the DLL isn't loaded
	CHECK(GetModuleHandleW(L"tegu_test_plugin.dll") == nullptr);
}

void finds_the_plugins_in_a_folder() {
	std::vector<plugin_description> plugins = find_plugins(plugin_folder);
	CHECK(plugins.size() == 1 && plugins[0].name == "Tegu test plugin");
	CHECK(find_plugins(plugin_folder / L"missing").empty());
}

void skips_files_that_are_not_plugins() {
	std::string error;
	wchar_t executable[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, executable, MAX_PATH);
	CHECK(!read_plugin(executable, error) && error == to_utf8(ui_string(str::plugin_catalog::no_info)));
	CHECK(!read_plugin(plugin_folder / L"missing.dll", error) && error == to_utf8(ui_string(str::plugin_catalog::not_a_dll)));
}

// A section of messages, each padded to the section's alignment, with a word of zeros between them as
// a linker may put there
std::vector<uint8_t> section(std::initializer_list<std::vector<uint8_t>> messages) {
	std::vector<uint8_t> bytes;
	for (const std::vector<uint8_t>& m : messages) {
		bytes.insert(bytes.end(), m.begin(), m.end());
		bytes.resize((bytes.size() + tegu_info_alignment - 1) / tegu_info_alignment * tegu_info_alignment + tegu_info_alignment);
	}
	return bytes;
}

std::vector<uint8_t> named(const char* name) {
	message_writer m(msg::plugin_info);
	m.add_text(msg::plugin_info_field::name, name);
	m.add_text(msg::plugin_info_field::version, "2.0");
	return m.bytes();
}

std::vector<uint8_t> role(int64_t kind) {
	message_writer m(msg::role);
	m.add_int(msg::role_field::kind, kind);
	return m.bytes();
}

void rejects_damaged_info() {
	std::string error;
	std::vector<uint8_t> damaged = named("Broken");
	damaged[4] = 0xFF; // a size past the end
	CHECK(!parse_plugin_info(damaged, error) && error == to_utf8(ui_string(str::plugin_catalog::damaged_info)));
	CHECK(!parse_plugin_info(section({role(msg::plays_files)}), error) && error == to_utf8(ui_string(str::plugin_catalog::no_info)));
	CHECK(!parse_plugin_info(section({named("")}), error) && error == to_utf8(ui_string(str::plugin_catalog::no_name)));

	// A pattern outside the start of the file
	message_writer outside(msg::role);
	outside.add_int(msg::role_field::kind, msg::plays_files);
	outside.begin_record(msg::role_field::pattern);
	outside.add_int(msg::pattern_field::offset, 5000);
	outside.add_bytes(msg::pattern_field::bytes, bytes("M.K."));
	outside.end_record();
	CHECK(!parse_plugin_info(section({named("Outside"), outside.bytes()}), error) && error == to_utf8(ui_string(str::plugin_catalog::pattern_outside_header)));
}

// Roles of a later version are kept, so the player can show them, and messages it doesn't know are
// skipped
void keeps_roles_it_doesnt_know() {
	message_writer later(77);
	later.add_text(1, "something new");
	std::string error;
	std::optional<plugin_description> p = parse_plugin_info(section({named("Both"), role(msg::visualizer), later.bytes(), role(9), role(msg::plays_files)}), error);
	CHECK(p.has_value());
	if (!p)
		return;
	CHECK(p->name == "Both" && p->version == "2.0");
	CHECK((p->roles == std::vector<int64_t>{msg::visualizer, 9, msg::plays_files}));
	CHECK(p->has_role(msg::visualizer) && p->has_role(msg::plays_files));
}

void a_pattern_claims_a_file_whatever_its_extension() {
	plugin_description tracker = plugin("tracker", {"mod"}, {{1080, "M.K."}});
	std::vector<uint8_t> header(2000, 0);
	std::memcpy(header.data() + 1080, "M.K.", 4);
	CHECK(plugin_claims(tracker, L"song.bin", header));
	CHECK(!plugin_claims(tracker, L"song.bin", bytes("short")));
}

void an_extension_claims_a_file_in_any_case() {
	plugin_description tracker = plugin("tracker", {"mod", "xm"});
	CHECK(plugin_claims(tracker, L"C:\\music\\Song.XM", bytes("")));
	CHECK(!plugin_claims(tracker, L"C:\\music\\song.mp3", bytes("")));
	CHECK(!plugin_claims(tracker, L"C:\\music\\xm", bytes("")));
	CHECK(file_extension(L"C:\\music\\Song.XM") == "xm");
	CHECK(file_extension(L"C:\\music\\song").empty());
}

void reads_the_fallback_role_without_running_the_plugin() {
	std::string error;
	std::optional<plugin_description> p = read_plugin(fallback_folder / L"tegu_test_fallback_plugin.dll", error);
	CHECK(p.has_value());
	if (!p)
		return;
	CHECK(p->fallback);
	CHECK((p->extensions == std::vector<std::string>{"fbk"}));
	CHECK(p->priority == 5);
	CHECK(GetModuleHandleW(L"tegu_test_fallback_plugin.dll") == nullptr);
}

void a_role_without_the_fallback_field_is_not_fallback() {
	std::string error;
	std::optional<plugin_description> p = parse_plugin_info(section({named("Plain"), role(msg::plays_files)}), error);
	CHECK(p.has_value() && !p->fallback);
	std::optional<plugin_description> test_plugin = read_plugin(plugin_folder / L"tegu_test_plugin.dll", error);
	CHECK(test_plugin.has_value() && !test_plugin->fallback);

	message_writer explicit_false(msg::role);
	explicit_false.add_int(msg::role_field::kind, msg::plays_files);
	explicit_false.add_bool(msg::role_field::fallback, false);
	p = parse_plugin_info(section({named("Plain"), explicit_false.bytes()}), error);
	CHECK(p.has_value() && !p->fallback);
}

void a_fallback_plugin_claims_a_file_no_one_else_claims() {
	std::string error;
	std::optional<plugin_description> fallback_plugin = read_plugin(fallback_folder / L"tegu_test_fallback_plugin.dll", error);
	std::optional<plugin_description> test_plugin = read_plugin(plugin_folder / L"tegu_test_plugin.dll", error);
	CHECK(fallback_plugin && test_plugin);
	if (!fallback_plugin || !test_plugin)
		return;
	CHECK(plugin_claims(*fallback_plugin, L"film.mkv", bytes("not a known header")));
	CHECK(plugin_claims(*fallback_plugin, L"no_extension", {}));
	CHECK(!plugin_claims(*test_plugin, L"film.mkv", bytes("not a known header")));
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc != 3) {
		std::fprintf(stderr, "usage: plugin_catalog_test <folder holding tegu_test_plugin.dll> <folder holding tegu_test_fallback_plugin.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	fallback_folder = argv[2];
	const test::test_case tests[] = {
		{"reads_a_plugins_info", reads_a_plugins_info},
		{"finds_the_plugins_in_a_folder", finds_the_plugins_in_a_folder},
		{"skips_files_that_are_not_plugins", skips_files_that_are_not_plugins},
		{"rejects_damaged_info", rejects_damaged_info},
		{"keeps_roles_it_doesnt_know", keeps_roles_it_doesnt_know},
		{"a_pattern_claims_a_file_whatever_its_extension", a_pattern_claims_a_file_whatever_its_extension},
		{"an_extension_claims_a_file_in_any_case", an_extension_claims_a_file_in_any_case},
		{"reads_the_fallback_role_without_running_the_plugin", reads_the_fallback_role_without_running_the_plugin},
		{"a_role_without_the_fallback_field_is_not_fallback", a_role_without_the_fallback_field_is_not_fallback},
		{"a_fallback_plugin_claims_a_file_no_one_else_claims", a_fallback_plugin_claims_a_file_no_one_else_claims},
	};
	return test::run_tests(tests);
}
