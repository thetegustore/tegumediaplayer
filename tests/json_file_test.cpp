// Reading and writing a JSON file, including files that are missing or broken, and reading values
// of the wrong type. Each test works in a folder of its own under the temporary folder.

#include "settings/json_file.hpp"

#include "support/check.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"

using namespace tegu;
using json = nlohmann::json;
using test::read_text;
using test::temporary_folder;
using test::write_text;

namespace {

void missing_file_reads_as_an_empty_object() {
	temporary_folder folder;
	json_file file(folder.path / "a.json");
	CHECK(file.load() == json::object());
}

void broken_files_read_as_an_empty_object_and_get_replaced() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "a.json";
	for (const char* text : {"{ not json", "[1, 2]", "5"}) {
		write_text(path, text);
		json_file file(path);
		CHECK(file.load() == json::object());
		CHECK(file.save({{"x", 1}}));
		CHECK(json_file(path).load() == json({{"x", 1}}));
	}
}

void save_makes_the_folder() {
	temporary_folder folder;
	std::filesystem::path path = folder.path / "a" / "b" / "a.json";
	CHECK(json_file(path).save(json::object()));
	CHECK(std::filesystem::exists(path));
	CHECK(!std::filesystem::exists(path.string() + ".tmp"));
}

void save_keeps_the_document() {
	temporary_folder folder;
	json_file file(folder.path / "a.json");
	CHECK(file.save({{"x", 1}}));
	CHECK(file.document() == json({{"x", 1}}));
	CHECK(json::parse(read_text(file.path())) == json({{"x", 1}}));
}

void failed_save_keeps_the_document() {
	json_file file({});
	CHECK(!file.save({{"x", 1}}));
	CHECK(file.document() == json::object());
}

void objects_are_found_only_with_the_right_type() {
	json document = {{"a", {{"x", 1}}}, {"b", 5}};
	CHECK(find_object(document, "a") == &document["a"]);
	CHECK(!find_object(document, "b"));
	CHECK(!find_object(document, "c"));

	object_at(document, "b")["y"] = 2;
	CHECK(document["b"] == json({{"y", 2}}));
	object_at(document, "a")["y"] = 2;
	CHECK(document["a"] == json({{"x", 1}, {"y", 2}}));
}

void values_of_the_wrong_type_leave_the_default() {
	json document = {{"s", "text"}, {"i", 42}, {"f", 1.5}, {"big", 1ll << 40}, {"huge", 1ull << 63}, {"low", -(1ll << 40)}};
	std::string s = "default";
	read_string(&document, "i", s);
	read_string(&document, "missing", s);
	read_string(nullptr, "s", s);
	CHECK(s == "default");
	read_string(&document, "s", s);
	CHECK(s == "text");

	int i = 7;
	for (const char* key : {"s", "f", "big", "huge", "low", "missing"})
		read_integer(&document, key, i);
	read_integer(nullptr, "i", i);
	CHECK(i == 7);
	read_integer(&document, "i", i);
	CHECK(i == 42);
}

void negative_integers_read() {
	json document = {{"i", -5}};
	int i = 0;
	read_integer(&document, "i", i);
	CHECK(i == -5);
}

}

int main() {
	const test::test_case tests[] = {
		{"missing_file_reads_as_an_empty_object", missing_file_reads_as_an_empty_object},
		{"broken_files_read_as_an_empty_object_and_get_replaced", broken_files_read_as_an_empty_object_and_get_replaced},
		{"save_makes_the_folder", save_makes_the_folder},
		{"save_keeps_the_document", save_keeps_the_document},
		{"failed_save_keeps_the_document", failed_save_keeps_the_document},
		{"objects_are_found_only_with_the_right_type", objects_are_found_only_with_the_right_type},
		{"values_of_the_wrong_type_leave_the_default", values_of_the_wrong_type_leave_the_default},
		{"negative_integers_read", negative_integers_read},
	};
	return test::run_tests(tests);
}
