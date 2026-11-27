#include "ffmpeg/describe.hpp"

#include "util/number_format.hpp"
#include "util/time_text.hpp"
#include "util/utf8.hpp"

#include <cctype>
#include <format>
#include <string>

namespace tegu::ffmpeg_plugin {

namespace {

using tegu::msg::info_group;

std::string text(const char* s) {
	return s ? s : "";
}

std::string count(int64_t value) {
	return to_utf8(count_text(value));
}

std::string decimal(double value, int decimals) {
	return to_utf8(decimal_text(value, decimals));
}

// Times longer than an hour show their hours
std::string duration_text(double seconds, double longest) {
	return to_utf8(format_time(seconds, longest >= 3600));
}

// A size in bytes with a binary unit, then the exact count, such as "1.5 MB (1,572,864 bytes)"
std::string size_text(int64_t bytes) {
	std::string exact = count(bytes) + (bytes == 1 ? " byte" : " bytes");
	if (bytes < 1024)
		return exact;
	constexpr const char* units[] = {"KB", "MB", "GB", "TB"};
	double scaled = double(bytes) / 1024;
	size_t unit = 0;
	for (; scaled >= 1024 && unit + 1 < std::size(units); scaled /= 1024)
		unit++;
	return decimal(scaled, 1) + " " + units[unit] + " (" + exact + ")";
}

std::string bitrate_text(double bits_per_second) {
	return count(std::llround(bits_per_second / 1000)) + " kb/s";
}

// "album_artist" and "ALBUM_ARTIST" both read "Album artist"
std::string readable_name(const char* key) {
	std::string name = text(key);
	for (char& c : name)
		c = c == '_' ? ' ' : char(std::tolower(static_cast<unsigned char>(c)));
	if (!name.empty())
		name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
	return name;
}

// The long name with the short one FFmpeg tools show, such as "H.264 / AVC / MPEG-4 AVC / MPEG-4
// part 10 (h264)"
std::string codec_text(AVCodecID id) {
	const AVCodecDescriptor* d = avcodec_descriptor_get(id);
	if (!d)
		return text(avcodec_get_name(id));
	return d->long_name ? text(d->long_name) + " (" + text(d->name) + ")" : text(d->name);
}

// Disposition flags, such as "default, forced"
std::string flags_text(int disposition) {
	std::string flags;
	for (unsigned bit = 1; bit != 0 && bit <= unsigned(disposition); bit <<= 1) {
		if (!(unsigned(disposition) & bit))
			continue;
		std::string name = text(av_disposition_to_string(int(bit)));
		for (char& c : name)
			c = c == '_' ? ' ' : c;
		if (!name.empty())
			flags += (flags.empty() ? "" : ", ") + name;
	}
	return flags;
}

const AVPacketSideData* side_data(const AVStream* st, AVPacketSideDataType type) {
	return av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, type);
}

// Posts the values of one stream, as audio or video, or as a stream of another kind by its name
class stream_poster {
public:
	stream_poster(const tegu::host& host, const AVStream* st) : m_host(host), m_index(st->index) {
		switch (st->codecpar->codec_type) {
		case AVMEDIA_TYPE_VIDEO:
			if (av::is_attached_picture(st))
				m_kind = "Cover art";
			else
				m_group = tegu::msg::video_group;
			break;
		case AVMEDIA_TYPE_AUDIO:
			m_group = tegu::msg::audio_group;
			break;
		case AVMEDIA_TYPE_SUBTITLE:
			m_kind = "Subtitles";
			break;
		case AVMEDIA_TYPE_ATTACHMENT:
			m_kind = "Attachment";
			break;
		case AVMEDIA_TYPE_DATA:
			m_kind = "Data";
			break;
		default:
			m_kind = "Other";
			break;
		}
	}

	void operator()(std::string_view name, std::string_view value) const {
		if (m_kind.empty())
			m_host.info(m_group, m_index, name, value);
		else
			m_host.info(m_index, m_kind, name, value);
	}

private:
	const tegu::host& m_host;
	int m_index;
	info_group m_group = tegu::msg::file_group;
	std::string m_kind;
};

void post_tags(const stream_poster& post, const AVDictionary* tags) {
	for (const AVDictionaryEntry* e = nullptr; (e = av_dict_iterate(tags, e));)
		post(readable_name(e->key), text(e->value));
}

void post_video_fields(const stream_poster& post, AVFormatContext* ic, AVStream* st) {
	const AVCodecParameters* par = st->codecpar;
	if (par->width > 0 && par->height > 0) {
		post("Size", std::format("{} \xC3\x97 {}", par->width, par->height));
		AVRational sar = av_guess_sample_aspect_ratio(ic, st, nullptr);
		if (sar.num <= 0 || sar.den <= 0)
			sar = {1, 1};
		AVRational dar;
		av_reduce(&dar.num, &dar.den, int64_t(par->width) * sar.num, int64_t(par->height) * sar.den, 1 << 20);
		post("Display aspect ratio", std::format("{}:{}", dar.num, dar.den));
		if (sar.num != sar.den)
			post("Pixel aspect ratio", std::format("{}:{}", sar.num, sar.den));
	}

	if (!av::is_attached_picture(st)) {
		AVRational rate = av_guess_frame_rate(ic, st, nullptr);
		if (rate.num > 0 && rate.den > 0)
			post("Frame rate", decimal(av_q2d(rate), 3) + " frames per second");
		switch (par->field_order) {
		case AV_FIELD_PROGRESSIVE:
			post("Scan", "Progressive");
			break;
		case AV_FIELD_TT:
		case AV_FIELD_TB:
			post("Scan", "Interlaced, top field first");
			break;
		case AV_FIELD_BB:
		case AV_FIELD_BT:
			post("Scan", "Interlaced, bottom field first");
			break;
		default:
			break;
		}
	}

	if (const AVPixFmtDescriptor* pix = av_pix_fmt_desc_get(AVPixelFormat(par->format)))
		post("Pixel format", std::format("{}, {} bits", pix->name, pix->comp[0].depth));
	if (par->color_range == AVCOL_RANGE_MPEG)
		post("Color range", "Limited");
	else if (par->color_range == AVCOL_RANGE_JPEG)
		post("Color range", "Full");
	if (par->color_primaries != AVCOL_PRI_UNSPECIFIED)
		post("Color primaries", text(av_color_primaries_name(par->color_primaries)));
	if (par->color_trc != AVCOL_TRC_UNSPECIFIED)
		post("Transfer characteristics", text(av_color_transfer_name(par->color_trc)));
	if (par->color_space != AVCOL_SPC_UNSPECIFIED)
		post("Color matrix", text(av_color_space_name(par->color_space)));
	if (par->chroma_location != AVCHROMA_LOC_UNSPECIFIED)
		post("Chroma location", text(av_chroma_location_name(par->chroma_location)));
	if (int turns = av::stream_rotation(st))
		post("Rotation", std::format("{} degrees clockwise", turns * 90));

	// HDR metadata
	if (const AVPacketSideData* sd = side_data(st, AV_PKT_DATA_MASTERING_DISPLAY_METADATA)) {
		auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(sd->data);
		if (m->has_luminance && m->min_luminance.den && m->max_luminance.den)
			post("Mastering display luminance", decimal(av_q2d(m->min_luminance), 4) + " to " + decimal(av_q2d(m->max_luminance), 4) + " nits");
	}
	if (const AVPacketSideData* sd = side_data(st, AV_PKT_DATA_CONTENT_LIGHT_LEVEL)) {
		auto* light = reinterpret_cast<const AVContentLightMetadata*>(sd->data);
		post("Maximum content light level", std::format("{} nits", light->MaxCLL));
		post("Maximum frame-average light level", std::format("{} nits", light->MaxFALL));
	}
	if (const AVPacketSideData* sd = side_data(st, AV_PKT_DATA_DOVI_CONF)) {
		auto* dovi = reinterpret_cast<const AVDOVIDecoderConfigurationRecord*>(sd->data);
		post("Dolby Vision", std::format("profile {}, level {}, compatibility {}", dovi->dv_profile, dovi->dv_level, dovi->dv_bl_signal_compatibility_id));
	}
}

void post_audio_fields(const stream_poster& post, const AVCodecParameters* par) {
	if (par->sample_rate > 0)
		post("Sample rate", std::format("{} Hz", par->sample_rate));
	if (par->ch_layout.nb_channels > 0) {
		// A layout without known speakers describes itself as only the count
		std::string channels = std::to_string(par->ch_layout.nb_channels);
		char layout[128];
		if (par->ch_layout.order != AV_CHANNEL_ORDER_UNSPEC && av_channel_layout_describe(&par->ch_layout, layout, sizeof(layout)) > 0)
			channels += std::string(" (") + layout + ")";
		post("Channels", channels);
	}
	if (const char* format = av_get_sample_fmt_name(AVSampleFormat(par->format)))
		post("Sample format", format);
	if (int bits = par->bits_per_raw_sample > 0 ? par->bits_per_raw_sample : par->bits_per_coded_sample; bits > 0)
		post("Bits per sample", std::to_string(bits));
}

// A stream whose tags stand for the file's lists them in the file's tags only
void post_stream(const tegu::host& host, AVFormatContext* ic, AVStream* st, double longest, bool file_tags) {
	const AVCodecParameters* par = st->codecpar;
	stream_poster post(host, st);
	post("Codec", codec_text(par->codec_id));
	if (par->codec_tag) {
		char tag[AV_FOURCC_MAX_STRING_SIZE] = {};
		post("Codec tag", av_fourcc_make_string(tag, par->codec_tag));
	}
	if (par->profile != AV_PROFILE_UNKNOWN) {
		if (const char* profile = avcodec_profile_name(par->codec_id, par->profile))
			post("Profile", profile);
	}

	if (par->codec_type == AVMEDIA_TYPE_VIDEO)
		post_video_fields(post, ic, st);
	else if (par->codec_type == AVMEDIA_TYPE_AUDIO)
		post_audio_fields(post, par);

	if (par->bit_rate > 0)
		post("Bitrate", bitrate_text(double(par->bit_rate)));
	if (st->duration != AV_NOPTS_VALUE && st->duration > 0)
		post("Length", duration_text(double(st->duration) * av_q2d(st->time_base), longest));
	if (st->nb_frames > 0)
		post("Frames", count(st->nb_frames));
	if (std::string flags = flags_text(st->disposition); !flags.empty())
		post("Flags", flags);
	if (!file_tags)
		post_tags(post, st->metadata);
}

}

void describe(const tegu::host& host, AVFormatContext* ic, std::span<const int> audio_tracks) {
	using tegu::msg::file_group;
	using tegu::msg::tag_group;
	double duration = ic->duration != AV_NOPTS_VALUE ? double(ic->duration) / AV_TIME_BASE : 0;
	double start = ic->start_time != AV_NOPTS_VALUE ? double(ic->start_time) / AV_TIME_BASE : 0;

	// The player shows the length itself
	if (const AVInputFormat* format = ic->iformat)
		host.info(file_group, "Format", format->long_name ? text(format->long_name) + " (" + text(format->name) + ")" : text(format->name));
	if (ic->start_time != AV_NOPTS_VALUE && ic->start_time != 0)
		host.info(file_group, "Start time", decimal(start, 3) + " seconds");
	if (int64_t size = ic->pb ? avio_size(ic->pb) : -1; size >= 0)
		host.info(file_group, "Size", size_text(size));
	if (ic->bit_rate > 0)
		host.info(file_group, "Overall bitrate", bitrate_text(double(ic->bit_rate)));

	// Ogg and Opus files keep their tags in the audio stream, and those stand for the file's
	for (const AVDictionaryEntry* e = nullptr; (e = av_dict_iterate(ic->metadata, e));)
		host.info(tag_group, readable_name(e->key), text(e->value));
	const AVStream* tag_stream = nullptr;
	if (av_dict_count(ic->metadata) == 0) {
		for (unsigned i = 0; i < ic->nb_streams && !tag_stream; i++) {
			const AVStream* st = ic->streams[i];
			if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO || av_dict_count(st->metadata) == 0)
				continue;
			for (const AVDictionaryEntry* e = nullptr; (e = av_dict_iterate(st->metadata, e));)
				host.info(tag_group, readable_name(e->key), text(e->value));
			tag_stream = st;
		}
	}

	for (unsigned i = 0; i < ic->nb_chapters; i++) {
		const AVChapter* chapter = ic->chapters[i];
		const AVDictionaryEntry* title = av_dict_get(chapter->metadata, "title", nullptr, 0);
		host.chapter(double(chapter->start) * av_q2d(chapter->time_base) - start, title ? text(title->value) : std::format("Chapter {}", i + 1));
	}

	for (unsigned i = 0; i < ic->nb_streams; i++)
		post_stream(host, ic, ic->streams[i], duration, ic->streams[i] == tag_stream);

	for (size_t track = 0; track < audio_tracks.size(); track++) {
		const AVStream* st = ic->streams[audio_tracks[track]];
		const AVDictionaryEntry* title = av_dict_get(st->metadata, "title", nullptr, 0);
		const AVDictionaryEntry* language = av_dict_get(st->metadata, "language", nullptr, 0);
		host.audio_track(int(track), title ? title->value : "", language ? language->value : "", st->index);
	}

	// The first attached picture is the cover art, as the bytes of its picture file
	for (unsigned i = 0; i < ic->nb_streams; i++) {
		const AVStream* st = ic->streams[i];
		if (av::is_attached_picture(st) && st->attached_pic.size > 0) {
			host.cover({st->attached_pic.data, size_t(st->attached_pic.size)});
			break;
		}
	}
}

}
