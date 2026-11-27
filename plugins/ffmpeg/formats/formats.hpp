#pragma once

#include "ffmpeg/formats/aac.hpp"
#include "ffmpeg/formats/aiff.hpp"
#include "ffmpeg/formats/alac.hpp"
#include "ffmpeg/formats/flac.hpp"
#include "ffmpeg/formats/mp3.hpp"
#include "ffmpeg/formats/opus.hpp"
#include "ffmpeg/formats/vorbis.hpp"
#include "ffmpeg/formats/wav.hpp"
#include "ffmpeg/formats/wavpack.hpp"

#include <array>
#include <string_view>

namespace tegu::ffmpeg_plugin {

// The formats the plugin exports to, in the order the export window lists them
inline constexpr std::array<const export_format*, 9> export_formats = {
	&formats::wav,
	&formats::aiff,
	&formats::flac,
	&formats::alac,
	&formats::wavpack,
	&formats::mp3,
	&formats::vorbis,
	&formats::opus,
	&formats::aac,
};

// What the encoder role declares of them
inline constexpr auto encoder_formats = [] {
	std::array<encoder_format, export_formats.size()> infos = {};
	for (size_t i = 0; i < export_formats.size(); i++)
		infos[i] = export_formats[i]->info;
	return infos;
}();

// The format with the ID, or null for an ID that is none
constexpr const export_format* find_export_format(std::string_view id) {
	for (const export_format* format : export_formats) {
		if (id == format->info.id)
			return format;
	}
	return nullptr;
}

}
