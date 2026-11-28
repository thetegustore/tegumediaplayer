// ReplayGain: the tags it reads, the gain of each mode, the preamp, the gain of files without tags,
// Opus's R128 tags and the peak that keeps the gain from clipping

#include "player/replay_gain.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <cmath>

using namespace tegu;

namespace {

double decibels(double factor) {
	return 20 * std::log10(factor);
}

bool same(double a, double b) {
	return std::fabs(a - b) < 1e-9;
}

replay_gain_tags tags_of(std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> pairs) {
	replay_gain_tags tags;
	for (const auto& [key, value] : pairs)
		read_replay_gain_tag(tags, key, value);
	return tags;
}

void tags_read_as_files_write_them() {
	replay_gain_tags tags = tags_of({{L"REPLAYGAIN_TRACK_GAIN", L"-6.52 dB"}, {L"replaygain_album_gain", L"+1.25 dB"}, {L"REPLAYGAIN_TRACK_PEAK", L"0.988"}, {L"ReplayGain_Album_Peak", L" 1.05 "}});
	CHECK(tags.track_gain && same(*tags.track_gain, -6.52));
	CHECK(tags.album_gain && same(*tags.album_gain, 1.25));
	CHECK(tags.track_peak && same(*tags.track_peak, 0.988));
	CHECK(tags.album_peak && same(*tags.album_peak, 1.05));

	// Other tags and values that aren't numbers change nothing
	replay_gain_tags before = tags;
	read_replay_gain_tag(tags, L"REPLAYGAIN_TRACK_GAIN", L"loud");
	read_replay_gain_tag(tags, L"TITLE", L"3 dB");
	CHECK(tags == before);
}

void each_mode_applies_its_gain_and_the_preamp_adds() {
	replay_gain_tags tags = tags_of({{L"REPLAYGAIN_TRACK_GAIN", L"-6 dB"}, {L"REPLAYGAIN_ALBUM_GAIN", L"-3 dB"}});
	replay_gain_options options;
	options.prevent_clipping = false;
	CHECK(replay_gain_factor(tags, options) == 1);

	options.mode = replay_gain_mode::track;
	CHECK(same(decibels(replay_gain_factor(tags, options)), -6));
	options.mode = replay_gain_mode::album;
	CHECK(same(decibels(replay_gain_factor(tags, options)), -3));
	options.preamp = 4;
	CHECK(same(decibels(replay_gain_factor(tags, options)), 1));
}

// A mode the file has no gain for takes the other's
void the_other_gain_stands_in() {
	replay_gain_options options;
	options.prevent_clipping = false;
	options.mode = replay_gain_mode::album;
	CHECK(same(decibels(replay_gain_factor(tags_of({{L"REPLAYGAIN_TRACK_GAIN", L"-5 dB"}}), options)), -5));
	options.mode = replay_gain_mode::track;
	CHECK(same(decibels(replay_gain_factor(tags_of({{L"REPLAYGAIN_ALBUM_GAIN", L"-2 dB"}}), options)), -2));
}

// The untagged gain applies alone, without the preamp
void a_file_without_tags_gets_the_untagged_gain() {
	replay_gain_options options;
	options.mode = replay_gain_mode::track;
	options.preamp = 6;
	options.untagged_gain = -7;
	CHECK(same(decibels(replay_gain_factor({}, options)), -7));
}

// RFC 7845 counts R128 gains in 1/256 dB from -23 LUFS, so a file measured at -14 LUFS has an R128
// gain of -9 dB and a ReplayGain gain of -4 dB, toward -18 LUFS. Both give the same factor.
void r128_tags_reach_the_replay_gain_target() {
	replay_gain_options options;
	options.prevent_clipping = false;
	replay_gain_tags r128 = tags_of({{L"R128_TRACK_GAIN", L"-2304"}, {L"R128_ALBUM_GAIN", L"-1024"}});
	replay_gain_tags replay = tags_of({{L"REPLAYGAIN_TRACK_GAIN", L"-4 dB"}, {L"REPLAYGAIN_ALBUM_GAIN", L"1 dB"}});
	for (replay_gain_mode mode : {replay_gain_mode::track, replay_gain_mode::album}) {
		options.mode = mode;
		CHECK(same(replay_gain_factor(r128, options), replay_gain_factor(replay, options)));
	}
}

// The gain stops where the tagged peak reaches full scale, and a quieter gain stays as it is
void the_tagged_peak_stays_within_full_scale() {
	replay_gain_options options;
	options.mode = replay_gain_mode::track;
	options.preamp = 10;
	replay_gain_tags tags = tags_of({{L"REPLAYGAIN_TRACK_GAIN", L"+3 dB"}, {L"REPLAYGAIN_TRACK_PEAK", L"0.5"}});
	CHECK(same(replay_gain_factor(tags, options) * 0.5, 1));
	options.preamp = 0;
	CHECK(same(decibels(replay_gain_factor(tags, options)), 3));
	options.preamp = 10;
	options.prevent_clipping = false;
	CHECK(same(decibels(replay_gain_factor(tags, options)), 13));

	// The peak of the gain that stands in goes with it
	options.prevent_clipping = true;
	options.mode = replay_gain_mode::album;
	CHECK(same(replay_gain_factor(tags, options) * 0.5, 1));
}

}

int main() {
	const test::test_case tests[] = {
		{"tags_read_as_files_write_them", tags_read_as_files_write_them},
		{"each_mode_applies_its_gain_and_the_preamp_adds", each_mode_applies_its_gain_and_the_preamp_adds},
		{"the_other_gain_stands_in", the_other_gain_stands_in},
		{"a_file_without_tags_gets_the_untagged_gain", a_file_without_tags_gets_the_untagged_gain},
		{"r128_tags_reach_the_replay_gain_target", r128_tags_reach_the_replay_gain_target},
		{"the_tagged_peak_stays_within_full_scale", the_tagged_peak_stays_within_full_scale},
	};
	return test::run_tests(tests);
}
