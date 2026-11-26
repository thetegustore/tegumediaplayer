#include "update/release.hpp"

#include "version.hpp"

#include <algorithm>
#include <charconv>
#include <format>

#include <nlohmann/json.hpp>

namespace tegu {

namespace {

// The links the player opens are on GitHub
constexpr std::string_view page_prefix = "https://github.com/";

// A whole number of up to nine digits from the start of the text, which it takes off
bool take_number(std::string_view& text, int& out) {
	if (text.empty() || text.front() < '0' || text.front() > '9')
		return false;
	const char* end = text.data() + std::min<size_t>(text.size(), 9);
	auto [stop, error] = std::from_chars(text.data(), end, out);
	if (error != std::errc() || stop == text.data())
		return false;
	text.remove_prefix(size_t(stop - text.data()));
	return true;
}

}

version current_version() {
	return {TEGU_VERSION_MAJOR, TEGU_VERSION_MINOR, TEGU_VERSION_PATCH, version_stage(TEGU_VERSION_STAGE), TEGU_VERSION_STAGE_NUMBER};
}

std::wstring version_text(const version& v) {
	std::wstring text = std::format(L"{}.{}.{}", v.major, v.minor, v.patch);
	switch (v.stage) {
	case version_stage::dev:
		text += L"-dev";
		break;
	case version_stage::beta:
		text += std::format(L"-beta.{}", v.stage_number);
		break;
	case version_stage::rc:
		text += std::format(L"-rc.{}", v.stage_number);
		break;
	case version_stage::release:
		break;
	}
	return text;
}

std::optional<version> parse_version(std::string_view tag) {
	if (!tag.empty() && (tag.front() == 'v' || tag.front() == 'V'))
		tag.remove_prefix(1);
	version v;
	if (!take_number(tag, v.major) || !tag.starts_with('.'))
		return std::nullopt;
	tag.remove_prefix(1);
	if (!take_number(tag, v.minor) || !tag.starts_with('.'))
		return std::nullopt;
	tag.remove_prefix(1);
	if (!take_number(tag, v.patch))
		return std::nullopt;
	if (tag.empty())
		return v;
	if (tag == "-dev") {
		v.stage = version_stage::dev;
		return v;
	}
	if (tag.starts_with("-beta."))
		v.stage = version_stage::beta;
	else if (tag.starts_with("-rc."))
		v.stage = version_stage::rc;
	else
		return std::nullopt;
	tag.remove_prefix(tag.find('.') + 1);
	if (!take_number(tag, v.stage_number) || !tag.empty())
		return std::nullopt;
	return v;
}

std::optional<release> parse_release(std::string_view json_text) {
	nlohmann::json document = nlohmann::json::parse(json_text, nullptr, false);
	if (!document.is_object())
		return std::nullopt;
	auto tag = document.find("tag_name");
	auto page = document.find("html_url");
	if (tag == document.end() || !tag->is_string() || page == document.end() || !page->is_string())
		return std::nullopt;
	std::optional<version> number = parse_version(tag->get<std::string>());
	std::string url = page->get<std::string>();
	if (!number || !url.starts_with(page_prefix))
		return std::nullopt;
	return release{*number, std::move(url)};
}

}
