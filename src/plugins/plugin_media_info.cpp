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

// A value of the video_format record, with a missing one as the default and a number no format has
// as one that makes the format invalid
int format_value(const record_reader& record, uint16_t id, int fallback) {
	return int(std::clamp<int64_t>(record.get_int(id).value_or(fallback), -1, 1000));
}

// The media message's video_format, or else the format its pixel_format names
video_format read_video_format(const record_reader& fields) {
	namespace f = msg::video_format_field;
	std::optional<record_reader> record = fields.get_record(msg::media_field::video_format);
	if (!record)
		return video_format_of_pixel_format(uint32_t(fields.get_int(msg::media_field::pixel_format).value_or(0)));
	video_format format;
	format.layout = tegu_video_layout(format_value(*record, f::layout, TEGU_LAYOUT_NONE));
	format.gpu = record->get_bool(f::gpu).value_or(false);
	format.depth = format_value(*record, f::bit_depth, 8);
	format.shift = format_value(*record, f::bit_shift, 0);
	format.chroma_shift_x = format_value(*record, f::chroma_shift_x, 0);
	format.chroma_shift_y = format_value(*record, f::chroma_shift_y, 0);
	return format;
}

// Ambisonic layout from the media message, when present and consistent with the channel count
ambisonic_format read_ambisonic(const record_reader& fields, int channels) {
	namespace af = msg::ambisonic_field;
	std::optional<record_reader> record = fields.get_record(msg::media_field::ambisonic);
	if (!record)
		return {};
	int64_t order = record->get_int(af::order).value_or(0);
	int64_t ordering = record->get_int(af::ordering).value_or(0);
	int64_t normalization = record->get_int(af::normalization).value_or(0);
	bool extra_stereo = record->get_bool(af::extra_stereo).value_or(false);
	if (order < 1 || order > 7)
		return {};
	if (ordering != TEGU_AMBISONIC_ORDER_ACN && ordering != TEGU_AMBISONIC_ORDER_FUMA)
		return {};
	if (normalization != TEGU_AMBISONIC_NORM_SN3D && normalization != TEGU_AMBISONIC_NORM_N3D && normalization != TEGU_AMBISONIC_NORM_FUMA)
		return {};

	// Furse-Malham is defined up to third order
	if ((ordering == TEGU_AMBISONIC_ORDER_FUMA || normalization == TEGU_AMBISONIC_NORM_FUMA) && order > 3)
		return {};
	ambisonic_format format = {int(order), tegu_ambisonic_order_scheme(ordering), tegu_ambisonic_normalization(normalization), extra_stereo};
	return format.total_channels() == channels ? format : ambisonic_format{};
}

// The speakers the media message names for the channels. A plugin built before speaker lists sends
// a channel mask, where 0 means the usual layout. Without either, 1 channel is mono and 2 are stereo.
speaker_layout read_speakers(const record_reader& fields, int channels) {
	namespace f = msg::media_field;
	speaker_layout speakers;
	fields.each(f::speaker, value_type::integer, [&](const field_view& field) {
		speakers.push_back(speaker_of_number(record_reader::int_of(field).value_or(-1)));
	});
	if (!speakers.empty())
		return speakers.size() == size_t(channels) ? speakers : speaker_layout();
	if (std::optional<int64_t> mask = fields.get_int(f::channel_mask)) {
		speakers = speakers_of_mask(uint32_t(*mask));
		return speakers.size() == size_t(channels) ? speakers : usual_layout(channels);
	}
	return channels <= 2 ? usual_layout(channels) : speaker_layout();
}

}

plugin_media read_plugin_media(const record_reader& fields) {
	namespace f = msg::media_field;
	plugin_media media;
	media.duration = fields.get_number(f::duration).value_or(-1);
	media.sample_rate = count(fields, f::sample_rate);
	media.channels = count(fields, f::channels);
	media.ambisonic = read_ambisonic(fields, media.channels);
	media.speakers = media.ambisonic.active() ? speaker_layout() : read_speakers(fields, media.channels);
	media.audio_track_count = count(fields, f::audio_track_count);
	media.width = count(fields, f::width);
	media.height = count(fields, f::height);
	media.format = read_video_format(fields);
	double pixel_aspect = fields.get_number(f::pixel_aspect_ratio).value_or(1);
	media.pixel_aspect = std::isfinite(pixel_aspect) && pixel_aspect >= 0.01 && pixel_aspect <= 100 ? pixel_aspect : 1;
	media.rotation = int(fields.get_int(f::rotation).value_or(0) & 3);
	media.color_primaries = color_code(fields.get_int(f::color_primaries).value_or(2));
	media.color_transfer = color_code(fields.get_int(f::color_transfer).value_or(2));
	media.color_matrix = color_code(fields.get_int(f::color_matrix).value_or(2));
	media.full_range = fields.get_bool(f::full_range).value_or(false);
	media.frame_rate = fields.get_number(f::frame_rate).value_or(0);
	media.video_stream = int(std::clamp<int64_t>(fields.get_int(f::video_stream).value_or(-1), -1, INT32_MAX));
	media.sub_track_count = count(fields, f::sub_track_count);
	media.audio_track = count(fields, f::audio_track);
	return media;
}

frame_info_slot read_frame_info(const record_reader& fields) {
	namespace f = msg::frame_info_field;
	frame_info_slot info = {};
	info.chroma_location = int32_t(std::clamp<int64_t>(fields.get_int(f::chroma_location).value_or(0), 0, 255));
	if (std::optional<record_reader> mastering = fields.get_record(f::mastering)) {
		namespace d = msg::mastering_field;
		info.has_mastering = 1;
		const uint16_t ids[10] = {d::red_x, d::red_y, d::green_x, d::green_y, d::blue_x, d::blue_y, d::white_x, d::white_y, d::min_luminance, d::max_luminance};
		for (int i = 0; i < 10; i++)
			info.mastering[i] = mastering->get_number(ids[i]).value_or(0);
	}
	if (std::optional<record_reader> light = fields.get_record(f::content_light)) {
		info.has_content_light = 1;
		info.max_cll = uint32_t(std::clamp<int64_t>(light->get_int(msg::content_light_field::max_cll).value_or(0), 0, UINT32_MAX));
		info.max_fall = uint32_t(std::clamp<int64_t>(light->get_int(msg::content_light_field::max_fall).value_or(0), 0, UINT32_MAX));
	}
	return info;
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
	case msg::statistics: {
		namespace s = msg::statistics_field;
		auto take_count = [&](uint16_t id, std::optional<int64_t>& count) {
			if (std::optional<int64_t> value = f.get_int(id))
				count = std::max<int64_t>(*value, 0);
		};
		take_count(s::bytes_read, m_statistics.bytes_read);
		take_count(s::video_skipped, m_statistics.video_skipped);
		if (std::optional<std::string_view> name = f.get_text(s::pixel_format))
			m_statistics.pixel_format = std::string(*name);
		if (std::optional<bool> gpu = f.get_bool(s::gpu_decoding))
			m_statistics.gpu_decoding = *gpu;
		return false;
	}
	case msg::info: {
		info_field field = {text(f, msg::info_field::name), text(f, msg::info_field::value), text(f, msg::info_field::key)};
		int64_t group = f.get_int(msg::info_field::group).value_or(-1);

		// A value about one stream goes with that stream, if the group or the kind says what kind it is
		std::optional<int64_t> stream = f.get_int(msg::info_field::stream);
		std::wstring kind = text(f, msg::info_field::kind);
		bool av_group = group == msg::audio_group || group == msg::video_group;
		if (stream && *stream >= 0 && *stream <= INT32_MAX && (av_group || !kind.empty())) {
			namespace s = str::media_info;
			if (kind.empty())
				kind = std::wstring(ui_string(group == msg::audio_group ? s::audio_kind : s::video_kind));
			stream_values& values = m_streams.try_emplace(int(*stream), stream_values{av_group ? msg::info_group(group) : msg::file_group, std::move(kind), {}}).first->second;
			values.fields.push_back(std::move(field));
			return true;
		}
		switch (group) {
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
		std::string language(f.get_text(msg::audio_track_field::language).value_or(""));
		std::wstring wide_language = from_utf8(language);
		int stream_index = int(std::clamp<int64_t>(f.get_int(msg::audio_track_field::stream).value_or(-1), -1, INT32_MAX));
		m_audio_tracks[int(*index)] = {name.empty() ? wide_language : wide_language.empty() ? name : name + L" " + wide_language, std::move(language), stream_index};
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
	for (const info_field& tag : info.tags)
		read_replay_gain_tag(info.replay_gain, tag.key.empty() ? tag.name : tag.key, tag.value);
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

	// The streams the plugin named by index come as they are. The audio and video that play get the
	// values of their group the plugin gave without a stream, and what the media message says where
	// the plugin gave no value of that name.
	std::map<int, stream_info> streams;
	for (const auto& [index, values] : m_streams)
		streams[index] = {index, values.kind, values.fields};
	auto add_missing = [](stream_info& stream, std::vector<info_field> from_media, const std::vector<info_field>& from_group) {
		std::erase_if(from_media, [&](const info_field& added) {
			return std::ranges::any_of(stream.fields, [&](const info_field& given) { return given.name == added.name; });
		});
		from_media.insert(from_media.end(), from_group.begin(), from_group.end());
		stream.fields.insert(stream.fields.begin(), from_media.begin(), from_media.end());
	};
	if (media.channels > 0) {
		int index = audio_stream(media.audio_track);
		stream_info& audio = streams[index];
		audio.index = index;
		audio.kind = std::wstring(ui_string(s::audio_kind));
		std::vector<info_field> fields = {{std::wstring(ui_string(s::sample_rate)), format_ui_string(s::hertz, media.sample_rate)}, {std::wstring(ui_string(s::channels)), std::to_wstring(media.channels)}};
		if (media.ambisonic.active())
			fields.push_back({std::wstring(ui_string(s::speakers)), from_utf8(describe_ambisonic(media.ambisonic))});
		else if (!media.speakers.empty())
			fields.push_back({std::wstring(ui_string(s::speakers)), from_utf8(describe_layout(media.speakers))});

		// Channels the player leaves silent, counted from 1
		std::wstring silent;
		for (size_t i = 0; i < media.speakers.size(); i++) {
			if (!has_position(media.speakers[i]))
				silent += (silent.empty() ? L"" : L", ") + std::to_wstring(i + 1);
		}
		if (!silent.empty())
			fields.push_back({std::wstring(ui_string(s::silent_channels)), format_ui_string(s::no_speaker_position, silent)});
		add_missing(audio, std::move(fields), m_audio);
	}
	if (media.width > 0) {
		int index = video_stream();
		stream_info& video = streams[index];
		video.index = index;
		video.kind = std::wstring(ui_string(s::video_kind));
		std::vector<info_field> fields = {{std::wstring(ui_string(s::size)), std::format(L"{} \U000000D7 {}", media.width, media.height)}};
		if (media.frame_rate > 0)
			fields.push_back({std::wstring(ui_string(s::frame_rate)), format_ui_string(s::frames_per_second, decimal_text(media.frame_rate, 3))});
		add_missing(video, std::move(fields), m_video);
	}
	for (auto& [index, stream] : streams)
		info.streams.push_back(std::move(stream));
	return info;
}

int plugin_file_messages::first_stream(msg::info_group group) const {
	for (const auto& [index, values] : m_streams) {
		if (values.group == group)
			return index;
	}
	return -1;
}

int plugin_file_messages::audio_stream(int track) const {
	if (auto named_track = m_audio_tracks.find(track); named_track != m_audio_tracks.end() && named_track->second.stream >= 0)
		return named_track->second.stream;
	int named = first_stream(msg::audio_group);
	if (named >= 0)
		return named;

	// The first index the plugin named no stream at
	int index = 0;
	while (m_streams.contains(index))
		index++;
	return index;
}

int plugin_file_messages::video_stream() const {
	if (m_media && m_media->video_stream >= 0)
		return m_media->video_stream;
	int named = first_stream(msg::video_group);
	if (named >= 0)
		return named;

	// After the audio, and clear of any stream the plugin named
	int index = m_media && m_media->channels > 0 ? audio_stream(m_media->audio_track) + 1 : 0;
	while (m_streams.contains(index))
		index++;
	return index;
}

std::wstring plugin_file_messages::audio_track_name(int index) const {
	auto named = m_audio_tracks.find(index);
	return named == m_audio_tracks.end() ? std::wstring() : named->second.name;
}

int plugin_file_messages::preferred_audio_track(const std::vector<std::string>& languages) const {
	for (const std::string& language : languages) {
		for (const auto& [index, track] : m_audio_tracks) {
			if (!track.language.empty() && _stricmp(track.language.c_str(), language.c_str()) == 0)
				return index;
		}
	}
	return -1;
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
