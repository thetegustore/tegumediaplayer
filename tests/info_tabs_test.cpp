// The groups each tab of the media information window shows for a file and its statistics

#include "app/media_info/info_tabs.hpp"
#include "ui_strings.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

using namespace tegu;

namespace {

media_info two_streams() {
	media_info info;
	info.file = {{L"Format", L"Matroska"}};
	info.streams = {
		{0, L"Video", {{L"Codec", L"H.264"}, {L"Size", L"160 \U000000D7 90"}}},
		{1, L"Audio", {{L"Codec", L"AAC"}}},
		{2, L"Audio", {{L"Codec", L"Opus"}}},
	};
	return info;
}

void tabs_come_in_order() {
	auto tabs = make_info_tabs();
	CHECK(tabs.size() == 4);
	if (tabs.size() != 4)
		return;
	CHECK(tabs[0]->id() == info_tab_id::general && tabs[0]->title() == ui_string(str::general_tab::title));
	CHECK(tabs[1]->id() == info_tab_id::metadata && tabs[1]->title() == ui_string(str::metadata_tab::title));
	CHECK(tabs[2]->id() == info_tab_id::codec && tabs[2]->title() == ui_string(str::codec_tab::title));
	CHECK(tabs[3]->id() == info_tab_id::statistics && tabs[3]->title() == ui_string(str::statistics_tab::title));
}

void metadata_leaves_out_empty_groups() {
	media_info info = two_streams();
	std::vector<info_group> groups = metadata_groups(info, {});
	CHECK(groups.size() == 1 && groups[0].title == ui_string(str::metadata_tab::file));

	info.tags = {{L"Title", L"A"}};
	info.chapters = {{L"0:00", L"Start"}};
	groups = metadata_groups(info, {});
	CHECK(groups.size() == 3 && groups[1].title == ui_string(str::metadata_tab::tags) && groups[2].title == ui_string(str::metadata_tab::chapters));
}

void codec_marks_the_playing_streams_and_how_they_play() {
	playback_statistics stats;
	stats.video_stream = 0;
	stats.audio_stream = 2;
	stats.gpu_decoding = true;
	stats.video_format = "nv12";
	stats.output = {48000, 2, 3};
	stats.output_detail = {output_mode::exclusive, sample_type::int16};
	std::vector<info_group> groups = codec_groups(two_streams(), stats);
	CHECK(groups.size() == 3);
	if (groups.size() != 3)
		return;

	namespace s = str::codec_tab;
	std::wstring video_kind = L"Video";
	std::wstring audio_kind = L"Audio";
	CHECK(groups[0].title == format_ui_string(s::playing_stream, format_ui_string(s::stream, 0, video_kind)));
	std::vector<info_field> video = {{L"Codec", L"H.264"}, {std::wstring(ui_string(s::decoded_on)), std::wstring(ui_string(s::graphics_card))},
		{std::wstring(ui_string(s::decoded_pixel_format)), L"nv12"}, {L"Size", L"160 \U000000D7 90"}};
	CHECK(groups[0].fields == video);

	CHECK(groups[1].title == format_ui_string(s::stream, 1, audio_kind));
	CHECK(groups[1].fields.size() == 1);

	CHECK(groups[2].title == format_ui_string(s::playing_stream, format_ui_string(s::stream, 2, audio_kind)));
	std::vector<info_field> audio = {{L"Codec", L"Opus"}, {std::wstring(ui_string(s::output_to_device)), format_ui_string(s::output_format, 48000, 2, ui_string(s::exclusive), ui_string(s::int16))}};
	CHECK(groups[2].fields == audio);
}

void codec_leaves_out_what_is_not_known_yet() {
	playback_statistics stats;
	stats.video_stream = 0;
	stats.audio_stream = 1;
	std::vector<info_group> groups = codec_groups(two_streams(), stats);
	CHECK(groups.size() == 3 && groups[0].fields.size() == 2 && groups[1].fields.size() == 1);
}

void statistics_show_the_kinds_that_play() {
	playback_statistics stats;
	stats.video_stream = 0;
	std::vector<info_group> groups = statistics_groups(two_streams(), stats);
	CHECK(groups.size() == 2 && groups[0].title == ui_string(str::statistics_tab::input) && groups[1].title == ui_string(str::statistics_tab::video));

	stats.video_stream = -1;
	stats.audio_stream = 1;
	stats.audio_gaps = 3;
	groups = statistics_groups(two_streams(), stats);
	CHECK(groups.size() == 2 && groups[1].title == ui_string(str::statistics_tab::audio));
	CHECK(groups.size() == 2 && groups[1].fields[1].value == L"3");
}

}

int main() {
	const test::test_case tests[] = {
		{"tabs_come_in_order", tabs_come_in_order},
		{"metadata_leaves_out_empty_groups", metadata_leaves_out_empty_groups},
		{"codec_marks_the_playing_streams_and_how_they_play", codec_marks_the_playing_streams_and_how_they_play},
		{"codec_leaves_out_what_is_not_known_yet", codec_leaves_out_what_is_not_known_yet},
		{"statistics_show_the_kinds_that_play", statistics_show_the_kinds_that_play},
	};
	return test::run_tests(tests);
}
