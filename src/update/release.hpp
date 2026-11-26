#pragma once

#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace tegu {

struct version {
	int major = 0;
	int minor = 0;
	int patch = 0;

	auto operator<=>(const version&) const = default;
};

// The version of this player
version current_version();

// The version as the user reads it, such as 1.2.3
std::wstring version_text(const version& v);

// The version in a release tag such as "v1.2.3" or "1.2.3". None for any other text.
std::optional<version> parse_version(std::string_view tag);

// A release published on GitHub
struct release {
	version number;
	std::string url; // its page, on github.com
};

// The release in what the GitHub API answers for the latest release of a repository. None when the
// answer isn't JSON, has no version tag, or doesn't link a github.com page.
std::optional<release> parse_release(std::string_view json);

}
