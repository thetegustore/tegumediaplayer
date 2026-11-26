// Reading versions and the release GitHub's API describes

#include "update/release.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <iterator>

using namespace tegu;

namespace {

void tags_with_and_without_v_are_versions() {
	CHECK(parse_version("1.2.3") == (version{1, 2, 3}));
	CHECK(parse_version("v0.10.0") == (version{0, 10, 0}));
	CHECK(parse_version("V12.0.7") == (version{12, 0, 7}));
}

void other_tags_are_not_versions() {
	for (const char* tag : {"", "v", "1", "1.2", "1.2.3.4", "1.2.3-rc1", "1.2.x", "-1.2.3", "v1..3", " 1.2.3", "1.2.3 ", "1234567890.0.0"})
		CHECK(!parse_version(tag));
}

void versions_compare_by_number_not_by_text() {
	CHECK((version{0, 10, 0}) > (version{0, 9, 9}));
	CHECK((version{1, 0, 0}) > (version{0, 99, 99}));
	CHECK((version{1, 2, 3}) == (version{1, 2, 3}));
	CHECK(!((version{1, 2, 3}) > (version{1, 2, 3})));
}

void version_text_is_the_numbers_and_the_stage() {
	CHECK(version_text(version{1, 20, 3}) == L"1.20.3");
	CHECK(version_text(version{1, 2, 3, version_stage::dev}) == L"1.2.3-dev");
	CHECK(version_text(version{1, 2, 3, version_stage::beta, 4}) == L"1.2.3-beta.4");
	CHECK(version_text(version{1, 2, 3, version_stage::rc, 12}) == L"1.2.3-rc.12");
}

void tags_with_a_stage_are_versions() {
	CHECK(parse_version("v0.5.0-dev") == (version{0, 5, 0, version_stage::dev}));
	CHECK(parse_version("0.5.0-beta.1") == (version{0, 5, 0, version_stage::beta, 1}));
	CHECK(parse_version("v0.5.0-rc.12") == (version{0, 5, 0, version_stage::rc, 12}));
}

void tags_with_another_stage_are_not_versions() {
	for (const char* tag : {"1.2.3-alpha.1", "1.2.3-beta", "1.2.3-beta.", "1.2.3-rc.x", "1.2.3-rc.1.2", "1.2.3-dev.1", "1.2.3-", "1.2.3+abc1234", "1.2.3-rc.-1"})
		CHECK(!parse_version(tag));
}

// A release comes after its candidates, betas and dev builds, and the next numbers after all of them
void stages_come_in_order() {
	version ordered[] = {
		{0, 5, 0, version_stage::dev},
		{0, 5, 0, version_stage::beta, 1},
		{0, 5, 0, version_stage::beta, 2},
		{0, 5, 0, version_stage::beta, 10},
		{0, 5, 0, version_stage::rc, 1},
		{0, 5, 0, version_stage::rc, 2},
		{0, 5, 0},
		{0, 5, 1, version_stage::dev},
		{0, 5, 1},
		{0, 6, 0, version_stage::dev},
	};
	for (size_t i = 0; i + 1 < std::size(ordered); i++)
		CHECK(ordered[i] < ordered[i + 1]);
}

// What the update check asks: only a release newer than the running build is worth telling about
void a_running_prerelease_is_older_than_its_release() {
	version running = *parse_version("0.5.0-rc.2");
	CHECK(*parse_version("0.5.0") > running);
	CHECK(!(*parse_version("0.4.0") > running));
	CHECK(!(*parse_version("0.5.0-dev") > running));
}

void a_release_has_its_version_and_page() {
	std::optional<release> r = parse_release(R"({"tag_name": "v1.4.0", "html_url": "https://github.com/thetegustore/tegumediaplayer/releases/tag/v1.4.0", "name": "x"})");
	CHECK(r && r->number == (version{1, 4, 0}));
	CHECK(r && r->url == "https://github.com/thetegustore/tegumediaplayer/releases/tag/v1.4.0");
}

void an_answer_that_is_not_a_release_is_none() {
	CHECK(!parse_release(""));
	CHECK(!parse_release("not json"));
	CHECK(!parse_release("[]"));
	CHECK(!parse_release(R"({"message": "Not Found"})"));
	CHECK(!parse_release(R"({"tag_name": "nightly", "html_url": "https://github.com/a/b"})"));
	CHECK(!parse_release(R"({"tag_name": 3, "html_url": "https://github.com/a/b"})"));
	CHECK(!parse_release(R"({"tag_name": "v1.0.0"})"));
}

// The page is what the player opens for the user, so it must be on GitHub
void a_page_off_github_is_refused() {
	CHECK(!parse_release(R"({"tag_name": "v1.0.0", "html_url": "https://example.com/releases"})"));
	CHECK(!parse_release(R"({"tag_name": "v1.0.0", "html_url": "http://github.com/a/b"})"));
	CHECK(!parse_release(R"({"tag_name": "v1.0.0", "html_url": "https://github.com.example.com/a"})"));
	CHECK(!parse_release(R"({"tag_name": "v1.0.0", "html_url": "file:///C:/Windows/System32/calc.exe"})"));
}

void this_player_has_a_version() {
	CHECK(current_version() > (version{0, 0, 0}));
}

}

int main() {
	const test::test_case tests[] = {
		{"tags_with_and_without_v_are_versions", tags_with_and_without_v_are_versions},
		{"other_tags_are_not_versions", other_tags_are_not_versions},
		{"versions_compare_by_number_not_by_text", versions_compare_by_number_not_by_text},
		{"version_text_is_the_numbers_and_the_stage", version_text_is_the_numbers_and_the_stage},
		{"tags_with_a_stage_are_versions", tags_with_a_stage_are_versions},
		{"tags_with_another_stage_are_not_versions", tags_with_another_stage_are_not_versions},
		{"stages_come_in_order", stages_come_in_order},
		{"a_running_prerelease_is_older_than_its_release", a_running_prerelease_is_older_than_its_release},
		{"a_release_has_its_version_and_page", a_release_has_its_version_and_page},
		{"an_answer_that_is_not_a_release_is_none", an_answer_that_is_not_a_release_is_none},
		{"a_page_off_github_is_refused", a_page_off_github_is_refused},
		{"this_player_has_a_version", this_player_has_a_version},
	};
	return test::run_tests(tests);
}
