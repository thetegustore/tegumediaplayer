// Each stream of the file, with how the streams that play are decoded and output

#include "app/media_info/info_tabs.hpp"
#include "app/media_info/list_tab.hpp"

#include "ui_strings.hpp"
#include "util/utf8.hpp"

namespace tegu {

namespace {

string_id mode_name(output_mode mode) {
	namespace s = str::codec_tab;
	switch (mode) {
	case output_mode::shared: return s::shared;
	case output_mode::exclusive: return s::exclusive;
	case output_mode::spatial: return s::spatial;
	}
	return s::shared;
}

string_id type_name(sample_type type) {
	namespace s = str::codec_tab;
	switch (type) {
	case sample_type::float32: return s::float32;
	case sample_type::int32: return s::int32;
	case sample_type::int24_in_32: return s::int24_in_32;
	case sample_type::int24: return s::int24;
	case sample_type::int16: return s::int16;
	}
	return s::float32;
}

}

std::vector<info_group> codec_groups(const media_info& info, const playback_statistics& stats) {
	namespace s = str::codec_tab;
	std::vector<info_group> groups;
	for (const stream_info& stream : info.streams) {
		info_group group = {format_ui_string(s::stream, stream.index, stream.kind), stream.fields};

		// What playing the stream takes goes under its codec
		std::vector<info_field> playing;
		if (stream.index == stats.video_stream && !stats.video_format.empty()) {
			playing.push_back({std::wstring(ui_string(s::decoded_on)), std::wstring(ui_string(stats.gpu_decoding ? s::graphics_card : s::processor))});
			playing.push_back({std::wstring(ui_string(s::decoded_pixel_format)), from_utf8(stats.video_format)});
		}
		if (stream.index == stats.audio_stream && stats.output.sample_rate > 0) {
			std::wstring format = format_ui_string(s::output_format, stats.output.sample_rate, stats.output.channels, ui_string(mode_name(stats.output_detail.mode)), ui_string(type_name(stats.output_detail.type)));
			playing.push_back({std::wstring(ui_string(s::output_to_device)), std::move(format)});
		}
		if (stream.index == stats.video_stream || stream.index == stats.audio_stream) {
			group.title = format_ui_string(s::playing_stream, group.title);
			group.fields.insert(group.fields.begin() + (group.fields.empty() ? 0 : 1), playing.begin(), playing.end());
		}
		groups.push_back(std::move(group));
	}
	return groups;
}

std::unique_ptr<info_tab> make_codec_tab() {
	return std::make_unique<list_tab>(info_tab_id::codec, ui_string(str::codec_tab::title), codec_list_id, codec_groups);
}

}
