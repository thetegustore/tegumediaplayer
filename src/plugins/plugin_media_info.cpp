#include "plugins/plugin_media_info.hpp"

#include "ui_strings.hpp"
#include "util/number_text.hpp"
#include "util/picture_bytes.hpp"
#include "util/time_text.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cstring>
#include <format>

namespace tegu {

namespace {

// H.273 leaves 0 reserved, and plugins that don't fill in their colors leave it there
uint8_t color_code(int64_t code) {
	return code <= 0 || code > 255 ? 2 : uint8_t(code);
}

int count(const record_reader& fields, uint16_t id) {
	return int(std::clamp<int64_t>(fields.get_int(id).value_or(0), 0, INT32_MAX));
}

std::wstring text(const record_reader& fields, uint16_t id) {
	return from_utf8(fields.get_text(id).value_or(""));
}

}

plugin_media read_plugin_media(const record_reader& fields) {
	namespace f = msg::media_field;
	plugin_media media;
	media.duration = fields.get_number(f::duration).value_or(-1);
	media.sample_rate = count(fields, f::sample_rate);
	media.channels = count(fields, f::channels);
	media.channel_mask = uint32_t(fields.get_int(f::channel_mask).value_or(0));
	media.audio_track_count = count(fields, f::audio_track_count);
	media.width = count(fields, f::width);
	media.height = count(fields, f::height);
	media.pixel_format = uint32_t(fields.get_int(f::pixel_format).value_or(0));
	media.color_primaries = color_code(fields.get_int(f::color_primaries).value_or(2));
	media.color_transfer = color_code(fields.get_int(f::color_transfer).value_or(2));
	media.color_matrix = color_code(fields.get_int(f::color_matrix).value_or(2));
	media.full_range = fields.get_bool(f::full_range).value_or(false);
	media.frame_rate = fields.get_number(f::frame_rate).value_or(0);
	media.sub_track_count = count(fields, f::sub_track_count);
	return media;
}

bool plugin_file_messages::take(std::span<const uint8_t> bytes) {
	std::optional<message_reader> m = message_reader::parse(bytes);
	if (!m)
		return false;
	const record_reader& f = m->fields;
	switch (m->type) {
	case msg::media:
		m_media = read_plugin_media(f);
		return true;
	case msg::error:
		m_error = f.get_text(msg::error_field::text).value_or("");
		return false;
	case msg::info: {
		info_field field = {text(f, msg::info_field::name), text(f, msg::info_field::value)};
		switch (f.get_int(msg::info_field::group).value_or(-1)) {
		case msg::file_group:
			m_file.push_back(std::move(field));
			return true;
		case msg::tag_group:
			m_tags.push_back(std::move(field));
			return true;
		case msg::audio_group:
			m_audio.push_back(std::move(field));
			return true;
		case msg::video_group:
			m_video.push_back(std::move(field));
			return true;
		default:
			return false;
		}
	}
	case msg::cover: {
		std::optional<std::span<const uint8_t>> picture = f.get_bytes(msg::cover_field::picture);
		if (!picture)
			return false;
		std::optional<int64_t> sub_track = f.get_int(msg::cover_field::sub_track);
		std::vector<uint8_t>& cover = sub_track ? m_sub_covers[int(*sub_track)] : m_cover;
		cover.assign(picture->begin(), picture->end());
		return true;
	}
	case msg::chapter: {
		std::optional<double> start = f.get_number(msg::chapter_field::start);
		if (!start || !(*start >= 0))
			return false;
		bool hours = m_media && m_media->duration >= 3600;
		m_chapters.push_back({format_time(*start, hours), text(f, msg::chapter_field::title)});
		return true;
	}
	case msg::audio_track: {
		std::optional<int64_t> index = f.get_int(msg::audio_track_field::index);
		if (!index || *index < 0)
			return false;
		std::wstring name = text(f, msg::audio_track_field::name);
		std::wstring language = text(f, msg::audio_track_field::language);
		m_audio_tracks[int(*index)] = name.empty() ? language : language.empty() ? name : name + L" " + language;
		return true;
	}
	case msg::sub_track: {
		std::optional<int64_t> index = f.get_int(msg::sub_track_field::index);
		if (!index || *index < 0)
			return false;
		m_sub_tracks[int(*index)] = {text(f, msg::sub_track_field::name), text(f, msg::sub_track_field::details), text(f, msg::sub_track_field::artist)};
		return true;
	}
	case msg::duration: {
		std::optional<double> seconds = f.get_number(msg::duration_field::seconds);
		if (!m_media || !seconds || !(*seconds >= 0))
			return false;
		m_media->duration = *seconds;
		return true;
	}
	default:
		return false;
	}
}

media_info plugin_file_messages::info(const std::wstring& path, const std::string& plugin_name, int sub_track) const {
	namespace s = str::media_info;
	plugin_media media = m_media.value_or(plugin_media());
	media_info info;
	info.path = path;
	info.file.push_back({std::wstring(ui_string(s::plugin)), from_utf8(plugin_name)});
	if (media.duration >= 0)
		info.file.push_back({std::wstring(ui_string(s::length)), format_time(media.duration, media.duration >= 3600)});
	info.file.insert(info.file.end(), m_file.begin(), m_file.end());
	info.tags = m_tags;
	info.chapters = m_chapters;

	// Sub-tracks the plugin names none for get their number
	for (int i = 0; i < media.sub_track_count; i++) {
		auto named = m_sub_tracks.find(i);
		if (named != m_sub_tracks.end() && !named->second.name.empty())
			info.sub_tracks.push_back({named->second.name, named->second.details});
		else
			info.sub_tracks.push_back({format_ui_string(s::sub_track, i + 1), named != m_sub_tracks.end() ? named->second.details : L""});
	}

	// What belongs to the sub-track that plays stands for the file's
	auto playing = m_sub_tracks.find(sub_track);
	if (playing != m_sub_tracks.end() && !playing->second.artist.empty()) {
		std::erase_if(info.tags, [](const info_field& tag) { return equal_ignoring_case(tag.name, L"Artist"); });
		info.tags.push_back({L"Artist", playing->second.artist});
	}
	const std::vector<uint8_t>& cover = cover_bytes(sub_track);
	if (!cover.empty())
		info.cover = decode_picture(cover, cover_size);

	stream_info audio = {0, std::wstring(ui_string(s::audio_kind)), {}};
	stream_info video = {media.channels > 0 ? 1 : 0, std::wstring(ui_string(s::video_kind)), {}};
	if (media.channels > 0) {
		audio.fields.push_back({std::wstring(ui_string(s::sample_rate)), format_ui_string(s::hertz, media.sample_rate)});
		audio.fields.push_back({std::wstring(ui_string(s::channels)), std::to_wstring(media.channels)});
		audio.fields.insert(audio.fields.end(), m_audio.begin(), m_audio.end());
		info.streams.push_back(std::move(audio));
	}
	if (media.width > 0) {
		video.fields.push_back({std::wstring(ui_string(s::size)), std::format(L"{} \U000000D7 {}", media.width, media.height)});
		if (media.frame_rate > 0)
			video.fields.push_back({std::wstring(ui_string(s::frame_rate)), format_ui_string(s::frames_per_second, decimal_text(media.frame_rate, 3))});
		video.fields.insert(video.fields.end(), m_video.begin(), m_video.end());
		info.streams.push_back(std::move(video));
	}
	return info;
}

std::wstring plugin_file_messages::audio_track_name(int index) const {
	auto named = m_audio_tracks.find(index);
	return named == m_audio_tracks.end() ? std::wstring() : named->second;
}

const std::vector<uint8_t>& plugin_file_messages::cover_bytes(int sub_track) const {
	auto sub_cover = m_sub_covers.find(sub_track);
	return sub_cover != m_sub_covers.end() ? sub_cover->second : m_cover;
}

std::optional<plugin_process::reply> wait_for_open(plugin_process& process, HANDLE wake, plugin_file_messages& messages) {
	for (;;) {
		std::optional<plugin_process::reply> reply = process.wait_reply(wake, process.timeouts().open_ms);
		if (!reply || reply->type != plugin_reply::message)
			return reply;
		if (std::optional<std::span<const uint8_t>> message = file_message(*reply))
			messages.take(*message);
	}
}

std::optional<std::span<const uint8_t>> file_message(const plugin_process::reply& reply) {
	uint32_t target = 0;
	if (reply.type != plugin_reply::message || reply.payload.size() < sizeof(target))
		return std::nullopt;
	std::memcpy(&target, reply.payload.data(), sizeof(target));
	if (target != uint32_t(plugin_target::file))
		return std::nullopt;
	return std::span<const uint8_t>(reply.payload).subspan(sizeof(target));
}

}
