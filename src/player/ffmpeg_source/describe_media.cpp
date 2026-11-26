#include "player/ffmpeg_source/describe_media.hpp"

#include "ffmpeg/ffmpeg.hpp"
#include "player/ffmpeg_source/decoder.hpp"
#include "ui_strings.hpp"
#include "util/number_text.hpp"
#include "util/time_text.hpp"
#include "util/utf8.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <format>

namespace tegu {

namespace {

std::wstring text(const char* s) {
	return s ? from_utf8(s) : std::wstring();
}

// Times longer than an hour show their hours
std::wstring duration_text(double seconds, double longest) {
	return format_time(seconds, longest >= 3600);
}

// "album_artist" and "ALBUM_ARTIST" both read "Album artist"
std::wstring readable_name(const char* key) {
	std::wstring name = text(key);
	for (wchar_t& c : name)
		c = c == L'_' ? L' ' : wchar_t(std::towlower(c));
	if (!name.empty())
		name[0] = wchar_t(std::towupper(name[0]));
	return name;
}

void add_tags(std::vector<info_field>& fields, const AVDictionary* tags) {
	for (const AVDictionaryEntry* e = nullptr; (e = av_dict_iterate(tags, e));)
		fields.push_back({readable_name(e->key), text(e->value)});
}

// The long name with the short one FFmpeg tools show, such as "H.264 / AVC / MPEG-4 AVC / MPEG-4
// part 10 (h264)"
std::wstring codec_text(AVCodecID id) {
	const AVCodecDescriptor* d = avcodec_descriptor_get(id);
	if (!d)
		return text(avcodec_get_name(id));
	return d->long_name ? text(d->long_name) + L" (" + text(d->name) + L")" : text(d->name);
}

std::wstring stream_kind(const AVStream* st) {
	namespace s = str::media_info;
	switch (st->codecpar->codec_type) {
	case AVMEDIA_TYPE_VIDEO:
		return std::wstring(ui_string(av::is_attached_picture(st) ? s::cover_art_kind : s::video_kind));
	case AVMEDIA_TYPE_AUDIO:
		return std::wstring(ui_string(s::audio_kind));
	case AVMEDIA_TYPE_SUBTITLE:
		return std::wstring(ui_string(s::subtitles_kind));
	case AVMEDIA_TYPE_ATTACHMENT:
		return std::wstring(ui_string(s::attachment_kind));
	case AVMEDIA_TYPE_DATA:
		return std::wstring(ui_string(s::data_kind));
	default:
		return std::wstring(ui_string(s::other_kind));
	}
}

// Disposition flags, such as "default, forced"
std::wstring flags_text(int disposition) {
	std::wstring flags;
	for (unsigned bit = 1; bit != 0 && bit <= unsigned(disposition); bit <<= 1) {
		if (!(unsigned(disposition) & bit))
			continue;
		std::wstring name = text(av_disposition_to_string(int(bit)));
		for (wchar_t& c : name)
			c = c == L'_' ? L' ' : c;
		if (!name.empty())
			flags += (flags.empty() ? L"" : L", ") + name;
	}
	return flags;
}

const AVPacketSideData* side_data(const AVStream* st, AVPacketSideDataType type) {
	return av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, type);
}

void add_video_fields(std::vector<info_field>& fields, AVFormatContext* ic, AVStream* st) {
	namespace s = str::media_info;
	const AVCodecParameters* par = st->codecpar;
	if (par->width > 0 && par->height > 0) {
		fields.push_back({std::wstring(ui_string(s::size)), std::format(L"{} \U000000D7 {}", par->width, par->height)});
		AVRational sar = av_guess_sample_aspect_ratio(ic, st, nullptr);
		if (sar.num <= 0 || sar.den <= 0)
			sar = {1, 1};
		AVRational dar;
		av_reduce(&dar.num, &dar.den, int64_t(par->width) * sar.num, int64_t(par->height) * sar.den, 1 << 20);
		fields.push_back({std::wstring(ui_string(s::display_aspect_ratio)), std::format(L"{}:{}", dar.num, dar.den)});
		if (sar.num != sar.den)
			fields.push_back({std::wstring(ui_string(s::pixel_aspect_ratio)), std::format(L"{}:{}", sar.num, sar.den)});
	}

	if (!av::is_attached_picture(st)) {
		AVRational rate = av_guess_frame_rate(ic, st, nullptr);
		if (rate.num > 0 && rate.den > 0)
			fields.push_back({std::wstring(ui_string(s::frame_rate)), format_ui_string(s::frames_per_second, decimal_text(av_q2d(rate), 3))});
		switch (par->field_order) {
		case AV_FIELD_PROGRESSIVE:
			fields.push_back({std::wstring(ui_string(s::scan)), std::wstring(ui_string(s::progressive))});
			break;
		case AV_FIELD_TT:
		case AV_FIELD_TB:
			fields.push_back({std::wstring(ui_string(s::scan)), std::wstring(ui_string(s::top_field_first))});
			break;
		case AV_FIELD_BB:
		case AV_FIELD_BT:
			fields.push_back({std::wstring(ui_string(s::scan)), std::wstring(ui_string(s::bottom_field_first))});
			break;
		default:
			break;
		}
	}

	if (const AVPixFmtDescriptor* pix = av_pix_fmt_desc_get(AVPixelFormat(par->format)))
		fields.push_back({std::wstring(ui_string(s::pixel_format)), format_ui_string(s::pixel_format_bits, text(pix->name), pix->comp[0].depth)});
	if (par->color_range == AVCOL_RANGE_MPEG)
		fields.push_back({std::wstring(ui_string(s::color_range)), std::wstring(ui_string(s::limited_range))});
	else if (par->color_range == AVCOL_RANGE_JPEG)
		fields.push_back({std::wstring(ui_string(s::color_range)), std::wstring(ui_string(s::full_range))});
	if (par->color_primaries != AVCOL_PRI_UNSPECIFIED)
		fields.push_back({std::wstring(ui_string(s::color_primaries)), text(av_color_primaries_name(par->color_primaries))});
	if (par->color_trc != AVCOL_TRC_UNSPECIFIED)
		fields.push_back({std::wstring(ui_string(s::transfer_characteristics)), text(av_color_transfer_name(par->color_trc))});
	if (par->color_space != AVCOL_SPC_UNSPECIFIED)
		fields.push_back({std::wstring(ui_string(s::color_matrix)), text(av_color_space_name(par->color_space))});
	if (par->chroma_location != AVCHROMA_LOC_UNSPECIFIED)
		fields.push_back({std::wstring(ui_string(s::chroma_location)), text(av_chroma_location_name(par->chroma_location))});
	if (int turns = av::stream_rotation(st))
		fields.push_back({std::wstring(ui_string(s::rotation)), format_ui_string(s::degrees_clockwise, turns * 90)});

	// HDR metadata
	if (const AVPacketSideData* sd = side_data(st, AV_PKT_DATA_MASTERING_DISPLAY_METADATA)) {
		auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(sd->data);
		if (m->has_luminance && m->min_luminance.den && m->max_luminance.den) {
			std::wstring range = format_ui_string(s::luminance_range, decimal_text(av_q2d(m->min_luminance), 4), decimal_text(av_q2d(m->max_luminance), 4));
			fields.push_back({std::wstring(ui_string(s::mastering_luminance)), range});
		}
	}
	if (const AVPacketSideData* sd = side_data(st, AV_PKT_DATA_CONTENT_LIGHT_LEVEL)) {
		auto* light = reinterpret_cast<const AVContentLightMetadata*>(sd->data);
		fields.push_back({std::wstring(ui_string(s::max_content_light)), format_ui_string(s::nits, light->MaxCLL)});
		fields.push_back({std::wstring(ui_string(s::max_frame_average_light)), format_ui_string(s::nits, light->MaxFALL)});
	}
	if (const AVPacketSideData* sd = side_data(st, AV_PKT_DATA_DOVI_CONF)) {
		auto* dovi = reinterpret_cast<const AVDOVIDecoderConfigurationRecord*>(sd->data);
		fields.push_back({std::wstring(ui_string(s::dolby_vision)), format_ui_string(s::dolby_vision_profile, dovi->dv_profile, dovi->dv_level, dovi->dv_bl_signal_compatibility_id)});
	}
}

void add_audio_fields(std::vector<info_field>& fields, const AVCodecParameters* par) {
	namespace s = str::media_info;
	if (par->sample_rate > 0)
		fields.push_back({std::wstring(ui_string(s::sample_rate)), format_ui_string(s::hertz, par->sample_rate)});
	if (par->ch_layout.nb_channels > 0) {
		// A layout without known speakers describes itself as only the count
		std::wstring channels = std::to_wstring(par->ch_layout.nb_channels);
		char layout[128];
		if (par->ch_layout.order != AV_CHANNEL_ORDER_UNSPEC && av_channel_layout_describe(&par->ch_layout, layout, sizeof(layout)) > 0)
			channels += L" (" + text(layout) + L")";
		fields.push_back({std::wstring(ui_string(s::channels)), channels});
	}
	if (const char* format = av_get_sample_fmt_name(AVSampleFormat(par->format)))
		fields.push_back({std::wstring(ui_string(s::sample_format)), text(format)});
	if (int bits = par->bits_per_raw_sample > 0 ? par->bits_per_raw_sample : par->bits_per_coded_sample; bits > 0)
		fields.push_back({std::wstring(ui_string(s::bits_per_sample)), std::to_wstring(bits)});
}

// The first attached picture, decoded and scaled down to fit cover_size
pixel_image decode_cover(const AVFormatContext* ic) {
	for (unsigned i = 0; i < ic->nb_streams; i++) {
		AVStream* st = ic->streams[i];
		if (!av::is_attached_picture(st) || st->attached_pic.size <= 0)
			continue;

		std::string error;
		av::codec_context_ptr ctx = open_codec(st, nullptr, 0, error);
		av::frame_ptr frame(av_frame_alloc());
		if (!ctx || avcodec_send_packet(ctx.get(), &st->attached_pic) < 0)
			continue;
		avcodec_send_packet(ctx.get(), nullptr);
		if (avcodec_receive_frame(ctx.get(), frame.get()) < 0 || frame->width <= 0 || frame->height <= 0)
			continue;

		double scale = std::min(1.0, double(cover_size) / std::max(frame->width, frame->height));
		pixel_image image;
		image.width = std::max(1, int(std::lround(frame->width * scale)));
		image.height = std::max(1, int(std::lround(frame->height * scale)));
		av::sws_ptr sws(sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format), image.width, image.height, AV_PIX_FMT_BGRA, SWS_AREA, nullptr, nullptr, nullptr));
		if (!sws)
			continue;
		image.pixels.resize(size_t(image.width) * size_t(image.height));
		uint8_t* dst[] = {reinterpret_cast<uint8_t*>(image.pixels.data())};
		int dst_stride[] = {image.width * 4};
		if (sws_scale(sws.get(), frame->data, frame->linesize, 0, frame->height, dst, dst_stride) != image.height)
			continue;
		return image;
	}
	return {};
}

// A stream whose tags stand for the file's lists them in the file's tags only
stream_info describe_stream(AVFormatContext* ic, AVStream* st, double longest, bool file_tags) {
	const AVCodecParameters* par = st->codecpar;
	stream_info info;
	info.index = st->index;
	info.kind = stream_kind(st);
	std::vector<info_field>& fields = info.fields;
	namespace s = str::media_info;

	fields.push_back({std::wstring(ui_string(s::codec)), codec_text(par->codec_id)});
	if (par->codec_tag) {
		char tag[AV_FOURCC_MAX_STRING_SIZE] = {};
		fields.push_back({std::wstring(ui_string(s::codec_tag)), text(av_fourcc_make_string(tag, par->codec_tag))});
	}
	if (par->profile != AV_PROFILE_UNKNOWN) {
		if (const char* profile = avcodec_profile_name(par->codec_id, par->profile))
			fields.push_back({std::wstring(ui_string(s::profile)), text(profile)});
	}

	if (par->codec_type == AVMEDIA_TYPE_VIDEO)
		add_video_fields(fields, ic, st);
	else if (par->codec_type == AVMEDIA_TYPE_AUDIO)
		add_audio_fields(fields, par);

	if (par->bit_rate > 0)
		fields.push_back({std::wstring(ui_string(s::bitrate)), bitrate_text(double(par->bit_rate))});
	if (st->duration != AV_NOPTS_VALUE && st->duration > 0)
		fields.push_back({std::wstring(ui_string(s::length)), duration_text(double(st->duration) * av_q2d(st->time_base), longest)});
	if (st->nb_frames > 0)
		fields.push_back({std::wstring(ui_string(s::frames)), count_text(st->nb_frames)});
	if (std::wstring flags = flags_text(st->disposition); !flags.empty())
		fields.push_back({std::wstring(ui_string(s::flags)), flags});
	if (!file_tags)
		add_tags(fields, st->metadata);
	return info;
}

}

media_info describe_media(AVFormatContext* ic) {
	namespace s = str::media_info;
	media_info info;
	double duration = ic->duration != AV_NOPTS_VALUE ? double(ic->duration) / AV_TIME_BASE : 0;

	info.path = text(ic->url);
	info.cover = decode_cover(ic);
	if (const AVInputFormat* format = ic->iformat)
		info.file.push_back({std::wstring(ui_string(s::format)), format->long_name ? text(format->long_name) + L" (" + text(format->name) + L")" : text(format->name)});
	if (ic->duration != AV_NOPTS_VALUE)
		info.file.push_back({std::wstring(ui_string(s::length)), duration_text(duration, duration)});
	if (ic->start_time != AV_NOPTS_VALUE && ic->start_time != 0)
		info.file.push_back({std::wstring(ui_string(s::start_time)), format_ui_string(s::seconds, decimal_text(double(ic->start_time) / AV_TIME_BASE, 3))});
	if (int64_t size = ic->pb ? avio_size(ic->pb) : -1; size >= 0)
		info.file.push_back({std::wstring(ui_string(s::size)), size_text(size)});
	if (ic->bit_rate > 0)
		info.file.push_back({std::wstring(ui_string(s::overall_bitrate)), bitrate_text(double(ic->bit_rate))});

	// Ogg and Opus files keep their tags in the audio stream, and those stand for the file's
	add_tags(info.tags, ic->metadata);
	const AVStream* tag_stream = nullptr;
	for (unsigned i = 0; i < ic->nb_streams && info.tags.empty(); i++) {
		const AVStream* st = ic->streams[i];
		if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && av_dict_count(st->metadata) > 0) {
			add_tags(info.tags, st->metadata);
			tag_stream = st;
		}
	}

	for (unsigned i = 0; i < ic->nb_chapters; i++) {
		const AVChapter* chapter = ic->chapters[i];
		double start = double(chapter->start) * av_q2d(chapter->time_base);
		const AVDictionaryEntry* title = av_dict_get(chapter->metadata, "title", nullptr, 0);
		info.chapters.push_back({duration_text(start, duration), title ? text(title->value) : format_ui_string(s::chapter, i + 1)});
	}

	for (unsigned i = 0; i < ic->nb_streams; i++)
		info.streams.push_back(describe_stream(ic, ic->streams[i], duration, ic->streams[i] == tag_stream));
	return info;
}

}
