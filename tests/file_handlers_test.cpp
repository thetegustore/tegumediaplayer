// Which handlers claim a file, and when a file opens without asking

#include "plugins/file_handlers.hpp"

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
	CHECK(handler_name("gone", plugins) == "gone");
}

void the_plugins_of_the_extension_claim_a_file() {
	CHECK((claiming_handlers(plugins, L"song.xm", {}) == std::vector<std::string>{"openmpt", "chiptune"}));
	CHECK((claiming_handlers(plugins, L"song.mod", {}) == std::vector<std::string>{"openmpt"}));
	CHECK(claiming_handlers(plugins, L"film.mkv", {}).empty());
}

void a_fallback_plugin_claims_every_file_in_its_place_by_priority() {
	plugin_description any = plugin(L"any.dll", "Any", {"xm"});
	any.fallback = true;
	any.priority = 5;
	plugin_description mod = plugin(L"openmpt.dll", "OpenMPT", {"xm", "mod"});
	mod.priority = 10;
	std::vector<plugin_description> list = {mod, any};
	CHECK((claiming_handlers(list, L"film.mkv", {}) == std::vector<std::string>{"any"}));
	CHECK((claiming_handlers(list, L"song.xm", {}) == std::vector<std::string>{"openmpt", "any"}));

	// A fallback plugin of the highest priority comes first
	any.priority = 20;
	list = {any, mod};
	CHECK((claiming_handlers(list, L"song.xm", {}) == std::vector<std::string>{"any", "openmpt"}));
}

void the_only_handler_opens_without_asking() {
	std::vector<std::string> claiming = {"any"};
	CHECK(settled_handler(claiming, {}, L"film.mkv") == "any");
}

void more_than_one_handler_asks() {
	std::vector<std::string> claiming = {"openmpt", "any"};
	CHECK(settled_handler(claiming, {}, L"song.mod").empty());
}

void no_handler_settles_a_file_none_claims() {
	CHECK(settled_handler({}, {}, L"film.mkv").empty());
}

void a_remembered_handler_opens_without_asking() {
	std::vector<std::string> claiming = {"openmpt", "chiptune", "any"};
	std::vector<remembered_handler> remembered = {{"mod", "openmpt"}, {"xm", "chiptune"}};
	CHECK(settled_handler(claiming, remembered, L"Song.XM") == "chiptune");
}

void a_remembered_handler_that_no_longer_claims_the_file_asks() {
	std::vector<std::string> claiming = {"openmpt", "any"};
	std::vector<remembered_handler> remembered = {{"xm", "chiptune"}};
	CHECK(settled_handler(claiming, remembered, L"song.xm").empty());
}

}

int main() {
	const test::test_case tests[] = {
		{"a_plugins_id_is_its_file_name", a_plugins_id_is_its_file_name},
		{"the_plugins_of_the_extension_claim_a_file", the_plugins_of_the_extension_claim_a_file},
		{"a_fallback_plugin_claims_every_file_in_its_place_by_priority", a_fallback_plugin_claims_every_file_in_its_place_by_priority},
		{"the_only_handler_opens_without_asking", the_only_handler_opens_without_asking},
		{"more_than_one_handler_asks", more_than_one_handler_asks},
		{"no_handler_settles_a_file_none_claims", no_handler_settles_a_file_none_claims},
		{"a_remembered_handler_opens_without_asking", a_remembered_handler_opens_without_asking},
		{"a_remembered_handler_that_no_longer_claims_the_file_asks", a_remembered_handler_that_no_longer_claims_the_file_asks},
	};
	return test::run_tests(tests);
}
