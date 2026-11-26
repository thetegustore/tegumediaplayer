// Each stream of the file, with how the streams that play are decoded and output

#include "app/media_info/info_tabs.hpp"
#include "app/media_info/list_tab.hpp"

#include "ui_strings.hpp"
#include "util/utf8.hpp"

namespace tegu {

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
		if (stream.index == stats.audio_stream && stats.output.sample_rate > 0)
			playing.push_back({std::wstring(ui_string(s::output_to_device)), format_ui_string(s::output_format, stats.output.sample_rate, stats.output.channels)});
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
