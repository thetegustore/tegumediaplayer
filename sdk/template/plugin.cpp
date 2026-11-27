// A plugin to start from. It plays tone files, text files such as "TONE 440 2" that ask for a sine
// tone of a frequency in hertz for a number of seconds.

#include <tegu/plugin.h>

// windows.h would otherwise define min and max as macros, which break std::min and std::max
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr int sample_rate = 48000;
constexpr int channels = 2;
constexpr uint32_t block_frames = 1024;

// What the user sets in the options window. The plugin reads it as it plays, so a change is heard at
// once.
struct settings {
	float volume; // percent
};

struct tone_file {
	const settings* user;
	double frequency = 0;
	uint64_t length = 0; // in frames
	uint64_t next = 0;   // the frame the next block starts at
	std::vector<float> samples = std::vector<float>(block_frames * channels);
};

// The file's text, read from its UTF-8 path
std::string read_text(const char* path) {
	int size = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
	std::wstring wide(size_t(std::max(size, 1)), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, path, -1, wide.data(), size);
	FILE* file = nullptr;
	if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file)
		return {};
	char text[64] = {};
	size_t read = fread(text, 1, sizeof(text) - 1, file);
	fclose(file);
	return std::string(text, read);
}

void* open(const tegu::host* host, const char* path, tegu_media* media) {
	double frequency = 0, seconds = 0;
	if (sscanf_s(read_text(path).c_str(), "TONE %lf %lf", &frequency, &seconds) != 2 || frequency <= 0 || seconds <= 0) {
		host->error("the file isn't a tone file");
		return nullptr;
	}

	auto* file = new tone_file;
	file->user = static_cast<const settings*>(host->settings());
	file->frequency = frequency;
	file->length = uint64_t(seconds * sample_rate);
	media->duration = seconds;
	media->sample_rate = sample_rate;
	media->channels = channels;
	media->speakers = tegu::layouts::stereo.data();
	media->audio_track_count = 1;

	// What the media information window shows
	host->info(tegu::msg::file_group, "Format", "Tone");
	host->info(tegu::msg::audio_group, "Frequency", std::to_string(int(frequency)) + " Hz");
	return file;
}

void close(void* file) {
	delete static_cast<tone_file*>(file);
}

int read_audio(void* handle, tegu_audio_block* block) {
	auto* file = static_cast<tone_file*>(handle);
	if (file->next >= file->length)
		return TEGU_RESULT_END;
	uint32_t frames = uint32_t(std::min<uint64_t>(block_frames, file->length - file->next));
	float amplitude = file->user->volume / 100;
	for (uint32_t i = 0; i < frames; i++) {
		double t = double(file->next + i) / sample_rate;
		float value = amplitude * float(std::sin(2 * 3.14159265358979 * file->frequency * t));
		for (int c = 0; c < channels; c++)
			file->samples[size_t(i) * channels + size_t(c)] = value;
	}
	block->samples = file->samples.data();
	block->frames = frames;
	block->time = double(file->next) / sample_rate;
	file->next += frames;
	return TEGU_RESULT_OK;
}

// A file without video ends its video at once
int read_video(void*, tegu_video_frame*) {
	return TEGU_RESULT_END;
}

int seek(void* handle, double seconds) {
	auto* file = static_cast<tone_file*>(handle);
	file->next = std::min(uint64_t(std::max(seconds, 0.0) * sample_rate), file->length);
	return TEGU_RESULT_OK;
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek};
	return &plugin;
}

}

TEGU_DEFINE_PLUGIN("My plugin", "1.0")
TEGU_PLAYS_FILES("tone", 0, get_plugin, TEGU_PATTERN(0, "TONE "))

TEGU_DEFINE_SETTINGS(settings,
	TEGU_NUMBER(volume, "Volume", 0.0f, 100.0f, 1.0f, 25.0f))
