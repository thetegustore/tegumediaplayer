// Which handlers claim a file, and when a file opens without asking

#include "plugins/file_handlers.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

plugin_description plugin(const wchar_t* file, const char* name, std::vector<std::string> extensions) {
	plugin_description p;
	p.path = std::filesystem::path(L"C:\\plugins") / file;
	p.name = name;
	p.extensions = std::move(extensions);
	return p;
}

const std::vector<plugin_description> plugins = {
	plugin(L"openmpt.dll", "OpenMPT", {"xm", "mod"}),
	plugin(L"chiptune.dll", "Chiptune", {"xm"}),
};

void a_plugins_id_is_its_file_name() {
	CHECK(plugin_id(plugins[0]) == "openmpt");
	CHECK(handler_name("openmpt", plugins) == "OpenMPT");
	CHECK(handler_name(ffmpeg_id, plugins) == to_utf8(ui_string(str::file_handlers::ffmpeg_name)));
	CHECK(handler_name("gone", plugins) == "gone");
}

void ffmpeg_claims_every_file_after_the_plugins() {
	CHECK((claiming_handlers(plugins, L"song.xm", {}) == std::vector<std::string>{"openmpt", "chiptune", ffmpeg_id}));
	CHECK((claiming_handlers(plugins, L"song.mod", {}) == std::vector<std::string>{"openmpt", ffmpeg_id}));
	CHECK((claiming_handlers(plugins, L"film.mkv", {}) == std::vector<std::string>{ffmpeg_id}));
}

void a_fallback_plugin_claims_every_file_in_its_place_by_priority() {
	plugin_description any = plugin(L"any.dll", "Any", {"xm"});
	any.fallback = true;
	any.priority = 5;
	plugin_description mod = plugin(L"openmpt.dll", "OpenMPT", {"xm", "mod"});
	mod.priority = 10;
	std::vector<plugin_description> list = {mod, any};
	CHECK((claiming_handlers(list, L"film.mkv", {}) == std::vector<std::string>{"any", ffmpeg_id}));
	CHECK((claiming_handlers(list, L"song.xm", {}) == std::vector<std::string>{"openmpt", "any", ffmpeg_id}));

	// A fallback plugin of the highest priority comes first
	any.priority = 20;
	list = {any, mod};
	CHECK((claiming_handlers(list, L"song.xm", {}) == std::vector<std::string>{"any", "openmpt", ffmpeg_id}));
}

void the_only_handler_opens_without_asking() {
	std::vector<std::string> claiming = {ffmpeg_id};
	CHECK(settled_handler(claiming, {}, L"film.mkv") == ffmpeg_id);
}

void more_than_one_handler_asks() {
	std::vector<std::string> claiming = {"openmpt", ffmpeg_id};
	CHECK(settled_handler(claiming, {}, L"song.mod").empty());
}

void a_remembered_handler_opens_without_asking() {
	std::vector<std::string> claiming = {"openmpt", "chiptune", ffmpeg_id};
	std::vector<remembered_handler> remembered = {{"mod", "openmpt"}, {"xm", "chiptune"}};
	CHECK(settled_handler(claiming, remembered, L"Song.XM") == "chiptune");
}

void a_remembered_handler_that_no_longer_claims_the_file_asks() {
	std::vector<std::string> claiming = {"openmpt", ffmpeg_id};
	std::vector<remembered_handler> remembered = {{"xm", "chiptune"}};
	CHECK(settled_handler(claiming, remembered, L"song.xm").empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"a_plugins_id_is_its_file_name", a_plugins_id_is_its_file_name},
		{"ffmpeg_claims_every_file_after_the_plugins", ffmpeg_claims_every_file_after_the_plugins},
		{"a_fallback_plugin_claims_every_file_in_its_place_by_priority", a_fallback_plugin_claims_every_file_in_its_place_by_priority},
		{"the_only_handler_opens_without_asking", the_only_handler_opens_without_asking},
		{"more_than_one_handler_asks", more_than_one_handler_asks},
		{"a_remembered_handler_opens_without_asking", a_remembered_handler_opens_without_asking},
		{"a_remembered_handler_that_no_longer_claims_the_file_asks", a_remembered_handler_that_no_longer_claims_the_file_asks},
	};
	return test::run_tests(tests);
}
