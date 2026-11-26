// A plugin for the tests. A file's first line, after "TEGUTEST ", says what the plugin does with it:
//   tone        two seconds of a sine tone on two audio tracks, with frames whose color follows the time
//               and the settings. While repeat is on, it plays on from the end at its loop start, 0.48 s.
//   gpu_bgra    the same, with the frames drawn on the GPU in 8-bit BGRA
//   gpu_rgb10   the same, with the frames drawn on the GPU in 10-bit RGB
//   songs       three sub-tracks of a tone without video, with red cover art, and a blue cover and an
//               artist of its own for the second sub-track
//   chapters    the tone with two chapters, a named audio track, and a length it corrects once it
//               reaches 1 s
//   fail_open   refuses the file with a reason
//   crash_open  crashes while opening
//   hang_open   stops responding while opening
//   crash_play  crashes half a second into the audio

#include <tegu/plugin.h>

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int sample_rate = 48000;
constexpr int channels = 2;
constexpr uint32_t block_frames = 1024;
constexpr double length = 2.0;
constexpr int width = 64;
constexpr int height = 36;
constexpr double frame_rate = 25;
constexpr double loop_start = 0.48; // on a frame's start
constexpr int song_count = 3;
constexpr int cover_size = 16;

// One setting of each type. Frames show the green, and describe reports the others.
struct test_settings {
	float green;
	bool loud;
	int shape;
	const char* label;
	const char* sample_file;
	const char* sample_folder;
};

struct test_file {
	std::string mode;
	const tegu::host* host = nullptr;
	const test_settings* settings = nullptr;
	int settings_changes = 0; // which frames show in their red
	ID3D11Device* device = nullptr; // for frames on the GPU
	bool length_corrected = false;
	int track = 0;
	bool repeat = false;
	uint64_t audio_frame = 0; // the next frame of audio to make
	int video_frame = 0;      // the next video frame to make
	std::vector<float> samples;
	std::vector<uint8_t> pixels;
};

void crash() {
	*static_cast<volatile int*>(nullptr) = 1;
}

std::string read_mode(const char* path) {
	int size = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
	std::wstring wide(size_t(size), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, path, -1, wide.data(), size);
	FILE* file = nullptr;
	if (_wfopen_s(&file, wide.c_str(), L"rb") != 0 || !file)
		return {};
	char line[64] = {};
	size_t read = fread(line, 1, sizeof(line) - 1, file);
	fclose(file);
	std::string text(line, read);
	if (text.rfind("TEGUTEST ", 0) != 0)
		return {};
	text = text.substr(9);
	return text.substr(0, text.find_first_of("\r\n "));
}

// A BMP file of a square of one color, bottom row first as BMP files go
std::vector<uint8_t> square_bmp(uint8_t red, uint8_t blue) {
	BITMAPFILEHEADER file = {};
	BITMAPINFOHEADER info = {sizeof(info), cover_size, cover_size, 1, 32, BI_RGB};
	uint32_t pixel_bytes = cover_size * cover_size * 4;
	file.bfType = 0x4d42; // "BM"
	file.bfOffBits = sizeof(file) + sizeof(info);
	file.bfSize = file.bfOffBits + pixel_bytes;
	std::vector<uint8_t> bytes(file.bfSize);
	std::memcpy(bytes.data(), &file, sizeof(file));
	std::memcpy(bytes.data() + sizeof(file), &info, sizeof(info));
	for (uint32_t i = file.bfOffBits; i < file.bfSize; i += 4) {
		bytes[i] = blue;
		bytes[i + 2] = red;
		bytes[i + 3] = 255;
	}
	return bytes;
}

// What the media information window shows, which the file reports as it opens
void describe(const tegu::host& host, const std::string& mode, const test_settings& s) {
	host.info(tegu::msg::file_group, "Format", "Tegu test");
	host.info(tegu::msg::tag_group, "Title", mode);
	host.info(tegu::msg::file_group, "Settings", std::string(s.loud ? "loud" : "quiet") + ", shape " + std::to_string(s.shape) + ", " + s.label + ", " + s.sample_file + ", " + s.sample_folder);
	if (mode == "chapters") {
		host.chapter(0, "Opening");
		host.chapter(1, "Second half");
		host.audio_track(1, "Higher", "eng");
	}
	if (mode != "songs")
		return;

	// The last song has no name of its own, and the second has an artist and a cover of its own
	host.info(tegu::msg::file_group, "Sub-track", std::to_string(host.sub_track()));
	host.describe_sub_track(0, "First song", "0:02");
	host.describe_sub_track(1, "Second song", "0:02", "Another Artist");
	host.info(tegu::msg::tag_group, "Artist", "Test Artist");
	host.cover(square_bmp(255, 0));
	host.cover(square_bmp(0, 255), 1);
}

void* open(const tegu::host* host, const char* path, tegu_media* media) {
	std::string mode = read_mode(path);
	if (mode == "crash_open")
		crash();
	if (mode == "hang_open")
		Sleep(INFINITE);
	if (mode == "fail_open" || mode.empty()) {
		host->error("the test file says no");
		return nullptr;
	}
	bool gpu = mode == "gpu_bgra" || mode == "gpu_rgb10";
	if (gpu && !host->d3d11_device()) {
		host->error("the test file needs a graphics card");
		return nullptr;
	}

	media->duration = length;
	media->sample_rate = sample_rate;
	media->channels = channels;
	media->audio_track_count = 2;
	if (mode == "songs") {
		media->sub_track_count = song_count;
	} else {
		media->width = width;
		media->height = height;
		media->pixel_format = mode == "gpu_bgra" ? TEGU_PIXELS_GPU_BGRA : mode == "gpu_rgb10" ? TEGU_PIXELS_GPU_RGB10 : TEGU_PIXELS_BGRA;
		media->frame_rate = frame_rate;
	}
	if (mode == "chapters")
		media->duration = 1.0; // corrected to the real length once the audio passes it

	auto* file = new test_file;
	file->mode = mode;
	file->host = host;
	file->settings = static_cast<const test_settings*>(host->settings());
	if (gpu)
		file->device = static_cast<ID3D11Device*>(host->d3d11_device());
	file->samples.resize(size_t(block_frames) * channels);
	file->pixels.resize(size_t(width) * height * 4);
	describe(*host, mode, *file->settings);
	return file;
}

void close(void* file) {
	delete static_cast<test_file*>(file);
}

int read_audio(void* handle, tegu_audio_block* block) {
	auto* file = static_cast<test_file*>(handle);
	uint64_t total = uint64_t(length * sample_rate);
	if (file->mode == "crash_play" && file->audio_frame >= sample_rate / 2)
		crash();
	if (file->audio_frame >= total && file->repeat)
		file->audio_frame = uint64_t(loop_start * sample_rate);
	if (file->audio_frame >= total)
		return TEGU_RESULT_END;
	if (file->mode == "chapters" && !file->length_corrected && file->audio_frame >= sample_rate) {
		file->host->duration(length);
		file->length_corrected = true;
	}

	// 440 Hz on the first track and 660 Hz on the second
	double frequency = file->track == 0 ? 440 : 660;
	uint32_t frames = uint32_t(std::min<uint64_t>(block_frames, total - file->audio_frame));
	for (uint32_t i = 0; i < frames; i++) {
		double t = double(file->audio_frame + i) / sample_rate;
		float value = float(0.25 * std::sin(2 * 3.14159265358979 * frequency * t));
		for (int c = 0; c < channels; c++)
			file->samples[size_t(i) * channels + size_t(c)] = value;
	}
	block->samples = file->samples.data();
	block->frames = frames;
	block->time = double(file->audio_frame) / sample_rate;
	file->audio_frame += frames;
	return TEGU_RESULT_OK;
}

int read_video(void* handle, tegu_video_frame* frame) {
	auto* file = static_cast<test_file*>(handle);
	if (file->video_frame >= int(length * frame_rate) && file->repeat)
		file->video_frame = int(std::lround(loop_start * frame_rate));
	if (file->video_frame >= int(length * frame_rate))
		return TEGU_RESULT_END;

	// The blue channel counts the frames, so a test can tell which frame shows. The green is the
	// setting's, and the red counts the changes of the settings.
	uint8_t blue = uint8_t(file->video_frame * 5);
	uint8_t green = uint8_t(file->settings->green);
	uint8_t red = uint8_t(64 + 10 * file->settings_changes);
	if (file->device) {
		Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
		file->device->GetImmediateContext(&context);
		if (FAILED(file->device->CreateRenderTargetView(static_cast<ID3D11Texture2D*>(frame->texture), nullptr, &target)))
			return TEGU_RESULT_ERROR;
		const float color[4] = {red / 255.0f, green / 255.0f, blue / 255.0f, 1};
		context->ClearRenderTargetView(target.Get(), color);
	} else {
		for (size_t i = 0; i < file->pixels.size(); i += 4) {
			file->pixels[i] = blue;
			file->pixels[i + 1] = green;
			file->pixels[i + 2] = red;
			file->pixels[i + 3] = 255;
		}
		frame->planes[0] = file->pixels.data();
		frame->strides[0] = width * 4;
	}
	frame->time = file->video_frame / frame_rate;
	frame->duration = 1 / frame_rate;
	file->video_frame++;
	return TEGU_RESULT_OK;
}

int seek(void* handle, double seconds) {
	auto* file = static_cast<test_file*>(handle);
	// Video lands on the frame at or before the time, and audio on a block boundary before it
	file->video_frame = std::max(0, int(seconds * frame_rate));
	file->audio_frame = uint64_t(std::max(0.0, seconds) * sample_rate) / block_frames * block_frames;
	return TEGU_RESULT_OK;
}

int select_audio_track(void* handle, int index) {
	static_cast<test_file*>(handle)->track = index;
	return TEGU_RESULT_OK;
}

int set_repeat(void* handle, int repeat) {
	static_cast<test_file*>(handle)->repeat = repeat != 0;
	return TEGU_RESULT_OK;
}

void settings_changed(void* handle) {
	static_cast<test_file*>(handle)->settings_changes++;
}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, select_audio_track, set_repeat, settings_changed};
	return &plugin;
}

}

TEGU_DEFINE_PLUGIN("Tegu test plugin", "1.0")
TEGU_PLAYS_FILES("tegutest|tgt", 10, get_plugin, TEGU_PATTERN(0, "TEGUTEST"))

TEGU_DEFINE_SETTINGS(test_settings,
	TEGU_LABEL("Settings for the tests"),
	TEGU_NUMBER(green, "Green", 0.0f, 255.0f, 0.5f, 128.0f),
	TEGU_TOGGLE(loud, "Loud", true),
	TEGU_CHOICE(shape, "Shape", "Sine|Square|Saw", 1),
	TEGU_TEXT(label, "Label", "plain"),
	TEGU_GROUP("Samples"),
	TEGU_FILE(sample_file, "Sample file", "Samples|*.smp"),
	TEGU_FOLDER(sample_folder, "Sample folder"),
	TEGU_END_GROUP())
