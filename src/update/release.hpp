#pragma once

#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace tegu {

// How far along a version is, in the order versions of the same numbers come: dev builds, then
// betas, then release candidates, then the release
enum class version_stage {
	dev,
	beta,
	rc,
	release,
};

struct version {
	int major = 0;
	int minor = 0;
	int patch = 0;
	version_stage stage = version_stage::release;
	int stage_number = 0; // the 2 of 1.2.3-rc.2, and 0 for dev and release

	auto operator<=>(const version&) const = default;
};

// The version of this player
version current_version();

// The version as the user reads it, such as 1.2.3 or 1.2.3-rc.2
std::wstring version_text(const version& v);

// The version in a release tag such as "v1.2.3" or "1.2.3", with "-dev", "-beta.N" or "-rc.N" after
// the numbers for a version that isn't a release. None for any other text.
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
