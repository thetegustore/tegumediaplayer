// The FFmpeg plugin, which plays the audio and video formats FFmpeg reads. It tries any file, beside
// the extensions it lists for the open dialog.

#include "ffmpeg/media_file.hpp"
#include "ffmpeg/options.hpp"

#include "ffmpeg_extensions.hpp"

#include <tegu/plugin.h>

namespace tegu::ffmpeg_plugin {

namespace {

media_file& file_of(void* file) {
	return *static_cast<media_file*>(file);
}

void* open(const tegu::host* host, const char* path, tegu_media* media) {
	std::string error;
	std::unique_ptr<media_file> file = media_file::open(*host, path, *media, error);
	if (!file) {
		host->error(error);
		return nullptr;
	}
	return file.release();
}

void close(void* file) {
	delete static_cast<media_file*>(file);
}

int read_audio(void* file, tegu_audio_block* block) {
	return file_of(file).read_audio(*block);
}

int read_video(void* file, tegu_video_frame* frame) {
	return file_of(file).read_video(*frame);
}

int seek(void* file, double seconds) {
	return file_of(file).seek(seconds);
}

int select_audio_track(void* file, int index) {
	return file_of(file).select_audio_track(index);
}

int set_repeat(void* file, int repeat) {
	file_of(file).set_repeat(repeat != 0);
	return TEGU_RESULT_OK;
}

void settings_changed(void* file) {
	file_of(file).settings_changed();
}

void set_seek_mode(void* file, int fast) {
	file_of(file).set_seek_mode(fast != 0);
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, select_audio_track, set_repeat, settings_changed, set_seek_mode};
	return &plugin;
}

}

}

TEGU_DEFINE_PLUGIN("FFmpeg", "1.0")
TEGU_PLAYS_ANY_FILE(TEGU_FFMPEG_EXTENSIONS, 0, tegu::ffmpeg_plugin::get_plugin)

TEGU_DEFINE_SETTINGS(tegu::ffmpeg_plugin::options,
	TEGU_TOGGLE(hardware_decoding, "Enable hardware acceleration", true))
