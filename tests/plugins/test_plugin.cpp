// A plugin for the tests. A file's first line, after "TEGUTEST ", says what the plugin does with it:
//   tone        two seconds of a sine tone on two audio tracks, with frames whose color follows the time
//               and the settings. While repeat is on, it plays on from the end at its loop start, 0.48 s.
//   gpu_bgra    the same, with the frames drawn on the GPU in 8-bit BGRA
//   gpu_rgb10   the same, with the frames drawn on the GPU in 10-bit RGB
//   legacy_i420 the tone with a fixed test picture in I420, which the plugin names only with
//               pixel_format
//   bgra, x2bgr10, i420, yuv444p, yuv422p10, yuv420p11, yuv420p16, yuv420p10_msb, nv12, p010, p012,
//   p016, gpu_nv12, gpu_p010, gpu_x2bgr10
//               the tone with a fixed test picture in the format that video_format names
//   frame_info  the I420 picture, with frame_info posts: from the start the content light level 1000
//               nits and the chroma location top left, and from frame 25 on the mastering display
//               peak 4000 nits and the chroma location center
//   rotated     the tone with a quarter turn of rotation
//   songs     three sub-tracks of a tone without video, with red cover art, and a blue cover and an
//               artist of its own for the second sub-track
//   chapters    the tone with two chapters, a named audio track, and a length it corrects once it
//               reaches 1 s
//   details     the tone with a video stream 0, an audio stream 1 and an audio stream 2 described by
//               index, and fixed statistics posted as the audio plays
//   fail_open   refuses the file with a reason
//   crash_open  crashes while opening
//   hang_open   stops responding while opening
//   crash_play  crashes half a second into the audio
//   stall       the tone in blocks of 64 frames, which stops decoding for 100 ms half a second into
//               the audio
//   speakers_51 the tone's audio in 5.1 in an order of its own, BR FC LFE FL BL FR, with channel i at
//               200 + 100 * i Hz
//   unknown_speaker
//               the tone's audio as front left, front right and a speaker of unknown position, with the
//               tone on the last only
//   unnamed_6ch six channels of the tone without speakers
//   wide_pixels the tone with pixels twice as wide as they are high
//   replay_gain the tone with a ReplayGain track gain of -6.0206 dB and a track peak of 0.25
//
// It also encodes mono and stereo to three formats: teguraw writes the float samples as they come,
// tegucrash crashes and tegufail fails at the first samples.
//
// Every seek reports the mode the plugin heard of, as the file's "Seek mode" info: "fast", "exact", or
// "none" when no mode came. The plugin takes no seek mode while the environment variable
// TEGU_TEST_NO_SEEK_MODE is set, as a plugin built before seek modes does not.

#include <tegu/plugin.h>

#include "support/test_delays.hpp"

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
constexpr int max_channels = 6;
constexpr uint32_t block_frames = 1024;
constexpr uint32_t stall_block_frames = 64;
constexpr DWORD stall_ms = 100;

// The speakers of the modes with other layouts than stereo
namespace sp = tegu::layouts;
constexpr tegu_speaker own_51_order[] = {sp::BR, sp::FC, sp::LFE, sp::FL, sp::BL, sp::FR};
constexpr tegu_speaker with_unknown[] = {sp::FL, sp::FR, TEGU_SPEAKER_UNKNOWN};
constexpr tegu_speaker binaural_pair[] = {sp::BIL, sp::BIR};
constexpr double length = 2.0;
constexpr uint32_t width = 64;
constexpr uint32_t height = 36;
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

// The fixed test picture: four bands of these colors, each a quarter of the width
struct band {
	uint8_t red, green, blue;
};
constexpr band bands[4] = {{200, 50, 50}, {50, 200, 50}, {50, 50, 200}, {128, 128, 128}};

struct format_mode {
	const char* name;
	tegu_video_format format;
};

namespace vf = tegu::video_formats;
constexpr format_mode format_modes[] = {
	{"bgra", vf::bgra},
	{"x2bgr10", vf::x2bgr10},
	{"i420", vf::i420},
	{"yuv444p", vf::planar(8, 0, 0)},
	{"yuv422p10", vf::planar(10, 1, 0)},
	{"yuv420p11", vf::planar(11, 1, 1)},
	{"yuv420p16", vf::planar(16, 1, 1)},
	{"yuv420p10_msb", vf::planar(10, 1, 1, 6)},
	{"nv12", vf::nv12},
	{"p010", vf::p010},
	{"p012", vf::p012},
	{"p016", vf::p016},
	{"gpu_nv12", vf::gpu_nv12},
	{"gpu_p010", vf::gpu_p010},
	{"gpu_x2bgr10", vf::gpu_x2bgr10},
	{"frame_info", vf::i420},
};

const format_mode* find_format_mode(const std::string& mode) {
	for (const format_mode& m : format_modes) {
		if (mode == m.name)
			return &m;
	}
	return nullptr;
}

// The test picture's planes in one buffer, as a frame of the format holds them
struct picture {
	std::vector<uint8_t> bytes;
	const uint8_t* planes[3] = {};
	uint32_t strides[3] = {};
};

// The code of a sample from R'G'B' in BT.709, in limited range, at the bit depth
uint32_t yuv_code(const band& c, int plane, int depth) {
	double r = c.red / 255.0, g = c.green / 255.0, b = c.blue / 255.0;
	double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
	double unit = double(1 << (depth - 8));
	switch (plane) {
	case 0:
		return uint32_t(std::lround((16 + 219 * y) * unit));
	case 1:
		return uint32_t(std::lround((128 + 224 * (b - y) / 1.8556) * unit));
	default:
		return uint32_t(std::lround((128 + 224 * (r - y) / 1.5748) * unit));
	}
}

picture make_picture(const tegu_video_format& f) {
	picture pic;
	auto bytes = uint32_t(f.bit_depth + f.bit_shift > 8 ? 2 : 1);
	uint32_t cw = width >> f.chroma_shift_x;
	uint32_t ch = height >> f.chroma_shift_y;
	auto sample = [&](uint8_t* at, uint32_t code) {
		code <<= f.bit_shift;
		at[0] = uint8_t(code);
		if (bytes == 2)
			at[1] = uint8_t(code >> 8);
	};
	auto band_at = [](uint32_t x) -> const band& { return bands[x / (width / 4)]; };

	if (f.layout == TEGU_LAYOUT_BGRA || f.layout == TEGU_LAYOUT_X2BGR10) {
		pic.strides[0] = width * 4;
		pic.bytes.resize(size_t(pic.strides[0]) * height);
		for (uint32_t y = 0; y < height; y++) {
			for (uint32_t x = 0; x < width; x++) {
				const band& c = band_at(x);
				uint8_t* p = pic.bytes.data() + size_t(y) * pic.strides[0] + size_t(x) * 4;
				if (f.layout == TEGU_LAYOUT_BGRA) {
					p[0] = c.blue, p[1] = c.green, p[2] = c.red, p[3] = 255;
				} else {
					auto ten = [](uint8_t v) { return uint32_t(std::lround(v * 1023 / 255.0)); };
					uint32_t value = ten(c.red) | ten(c.green) << 10 | ten(c.blue) << 20 | 3u << 30;
					std::memcpy(p, &value, 4);
				}
			}
		}
		pic.planes[0] = pic.bytes.data();
		return pic;
	}

	// Planar Y, U and V, or Y and interleaved U and V
	bool planar = f.layout == TEGU_LAYOUT_PLANAR;
	uint32_t strides[3] = {width * bytes, planar ? cw * bytes : cw * 2 * bytes, cw * bytes};
	uint32_t rows[3] = {height, ch, ch};
	uint32_t count = planar ? 3 : 2;
	uint32_t offsets[3] = {};
	size_t total = 0;
	for (uint32_t p = 0; p < count; p++) {
		offsets[p] = uint32_t(total);
		pic.strides[p] = strides[p];
		total += size_t(strides[p]) * rows[p];
	}
	pic.bytes.resize(total);
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < width; x++)
			sample(pic.bytes.data() + offsets[0] + size_t(y) * strides[0] + size_t(x) * bytes, yuv_code(band_at(x), 0, f.bit_depth));
	}
	for (uint32_t y = 0; y < ch; y++) {
		for (uint32_t x = 0; x < cw; x++) {
			const band& c = band_at(x << f.chroma_shift_x);
			if (planar) {
				sample(pic.bytes.data() + offsets[1] + size_t(y) * strides[1] + size_t(x) * bytes, yuv_code(c, 1, f.bit_depth));
				sample(pic.bytes.data() + offsets[2] + size_t(y) * strides[2] + size_t(x) * bytes, yuv_code(c, 2, f.bit_depth));
			} else {
				uint8_t* uv = pic.bytes.data() + offsets[1] + size_t(y) * strides[1] + size_t(x) * 2 * bytes;
				sample(uv, yuv_code(c, 1, f.bit_depth));
				sample(uv + bytes, yuv_code(c, 2, f.bit_depth));
			}
		}
	}
	for (uint32_t p = 0; p < count; p++)
		pic.planes[p] = pic.bytes.data() + offsets[p];
	return pic;
}

// What frame_info says from this video frame on in the frame_info mode
constexpr int info_change_frame = 25;

void post_frame_info(const tegu::host& host, bool changed_phase) {
	tegu_frame_info info = {};
	if (!changed_phase) {
		info.chroma_location = 3; // top left
		info.has_content_light = 1;
		info.max_cll = 1000;
		info.max_fall = 400;
	} else {
		info.chroma_location = 2; // center
		info.has_mastering = 1;
		info.mastering = {{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}, {0.3127, 0.3290}, 0.005, 4000};
	}
	host.frame_info(info);
}

struct test_file {
	std::string mode;
	const tegu::host* host = nullptr;
	const test_settings* settings = nullptr;
	int settings_changes = 0; // which frames show in their red
	ID3D11Device* device = nullptr; // for frames on the GPU
	bool length_corrected = false;
	int track = 0;
	int channels = 2;
	bool repeat = false;
	const char* seek_mode = "none"; // what the player last said
	bool statistics_posted = false;
	bool stalled = false;     // of the stall mode, whether it has stopped yet
	uint64_t audio_frame = 0; // the next frame of audio to make
	int video_frame = 0;      // the next video frame to make
	std::vector<float> samples;
	std::vector<uint8_t> pixels;
	bool has_picture = false; // frames show the fixed picture
	picture fixed;
	int posted_phase = -1; // of the frame_info mode, what the last frame_info post said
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
	if (mode == "tone")
		host.tag("Album artist", "album_artist", "Test Album Artist");
	if (mode == "replay_gain") {
		host.tag("ReplayGain track gain", "REPLAYGAIN_TRACK_GAIN", "-6.0206 dB");
		host.tag("ReplayGain track peak", "REPLAYGAIN_TRACK_PEAK", "0.25");
	}
	host.info(tegu::msg::file_group, "Settings", std::string(s.loud ? "loud" : "quiet") + ", shape " + std::to_string(s.shape) + ", " + s.label + ", " + s.sample_file + ", " + s.sample_folder);
	if (mode == "details") {
		host.info(tegu::msg::video_group, 0, "Codec", "Test video");
		host.info(tegu::msg::audio_group, 1, "Codec", "Test audio");
		host.info(tegu::msg::audio_group, 2, "Codec", "Test commentary");
	}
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
	const format_mode* picture_mode = find_format_mode(mode);
	bool gpu = mode == "gpu_bgra" || mode == "gpu_rgb10" || (picture_mode && picture_mode->format.gpu);
	if (gpu && !host->d3d11_device()) {
		host->error("the test file needs a graphics card");
		return nullptr;
	}

	media->duration = length;
	media->sample_rate = sample_rate;
	media->channels = 2;
	media->speakers = sp::stereo.data();
	if (mode == "speakers_51") {
		media->channels = 6;
		media->speakers = own_51_order;
	} else if (mode == "unknown_speaker") {
		media->channels = 3;
		media->speakers = with_unknown;
	} else if (mode == "unnamed_6ch") {
		media->channels = 6;
		media->speakers = nullptr;
	} else if (mode == "binaural") {
		media->channels = 2;
		media->speakers = binaural_pair;
	}
	media->audio_track_count = 2;
	if (mode == "songs") {
		media->sub_track_count = song_count;
	} else {
		media->width = width;
		media->height = height;
		media->frame_rate = frame_rate;
		if (picture_mode) {
			media->video_format = picture_mode->format;
		} else if (mode == "legacy_i420") {
			media->pixel_format = TEGU_PIXELS_I420;
		} else {
			media->pixel_format = mode == "gpu_bgra" ? TEGU_PIXELS_GPU_BGRA : mode == "gpu_rgb10" ? TEGU_PIXELS_GPU_RGB10 : TEGU_PIXELS_BGRA;
		}
		if (picture_mode || mode == "legacy_i420")
			media->color = {1, 1, 1, 0}; // BT.709, limited range
		if (mode == "rotated")
			media->rotation = 1;
		if (mode == "wide_pixels")
			media->pixel_aspect = 2;
	}
	if (mode == "chapters")
		media->duration = 1.0; // corrected to the real length once the audio passes it

	auto* file = new test_file;
	file->mode = mode;
	file->host = host;
	file->settings = static_cast<const test_settings*>(host->settings());
	if (gpu)
		file->device = static_cast<ID3D11Device*>(host->d3d11_device());
	file->channels = media->channels;
	file->samples.resize(size_t(block_frames) * max_channels);
	file->pixels.resize(size_t(width) * height * 4);
	if (picture_mode || mode == "legacy_i420") {
		file->has_picture = true;
		file->fixed = make_picture(picture_mode ? picture_mode->format : vf::i420);
	}
	describe(*host, mode, *file->settings);
	return file;
}

void close(void* file) {
	delete static_cast<test_file*>(file);
}

int read_audio(void* handle, tegu_audio_block* block) {
	tegu::test::pause_now_and_then();
	auto* file = static_cast<test_file*>(handle);
	uint64_t total = uint64_t(length * sample_rate);
	if (file->mode == "crash_play" && file->audio_frame >= sample_rate / 2)
		crash();
	if (file->mode == "details" && !file->statistics_posted) {
		file->statistics_posted = true;
		tegu::playback_counts counts;
		counts.bytes_read = 123456;
		counts.video_skipped = 3;
		counts.pixel_format = "test_format";
		counts.gpu_decoding = true;
		file->host->statistics(counts);
	}
	if (file->audio_frame >= total && file->repeat)
		file->audio_frame = uint64_t(loop_start * sample_rate);
	if (file->audio_frame >= total)
		return TEGU_RESULT_END;
	if (file->mode == "chapters" && !file->length_corrected && file->audio_frame >= sample_rate) {
		file->host->duration(length);
		file->length_corrected = true;
	}

	if (file->mode == "stall" && !file->stalled && file->audio_frame >= sample_rate / 2) {
		file->stalled = true;
		Sleep(stall_ms);
	}

	// 440 Hz on the first track and 660 Hz on the second
	double frequency = file->track == 0 ? 440 : 660;
	uint32_t frames = uint32_t(std::min<uint64_t>(file->mode == "stall" ? stall_block_frames : block_frames, total - file->audio_frame));
	int channels = file->channels;
	for (uint32_t i = 0; i < frames; i++) {
		double t = double(file->audio_frame + i) / sample_rate;
		float value = float(0.25 * std::sin(2 * 3.14159265358979 * frequency * t));
		for (int c = 0; c < channels; c++) {
			float sample = value;
			if (file->mode == "speakers_51")
				sample = float(0.25 * std::sin(2 * 3.14159265358979 * (200 + 100 * c) * t));
			else if (file->mode == "unknown_speaker")
				sample = c == 2 ? value : 0.0f;
			else if (file->mode == "binaural" || file->mode == "left_only")
				sample = c == 0 ? value : 0.0f;
			file->samples[size_t(i) * channels + size_t(c)] = sample;
		}
	}
	block->samples = file->samples.data();
	block->frames = frames;
	block->time = double(file->audio_frame) / sample_rate;
	file->audio_frame += frames;
	return TEGU_RESULT_OK;
}

int read_video(void* handle, tegu_video_frame* frame) {
	tegu::test::pause_now_and_then();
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
	if (file->has_picture) {
		if (file->device) {
			// Textures that can't be drawn into take the picture's bytes, planes one after the other
			Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
			file->device->GetImmediateContext(&context);
			context->UpdateSubresource(static_cast<ID3D11Texture2D*>(frame->texture), 0, nullptr, file->fixed.bytes.data(), file->fixed.strides[0], 0);
		} else {
			for (int p = 0; p < 3; p++) {
				frame->planes[p] = file->fixed.planes[p];
				frame->strides[p] = file->fixed.strides[p];
			}
		}
		if (file->mode == "frame_info") {
			int phase = file->video_frame >= info_change_frame ? 1 : 0;
			if (phase != file->posted_phase) {
				post_frame_info(*file->host, phase == 1);
				file->posted_phase = phase;
			}
		}
	} else if (file->device) {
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
	file->host->info(tegu::msg::file_group, "Seek mode", file->seek_mode);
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

void set_seek_mode(void* handle, int fast) {
	static_cast<test_file*>(handle)->seek_mode = fast ? "fast" : "exact";
}

// The test encoder writes the samples as they come, 32-bit float, to a file of its own format. Its
// other formats crash or fail at the first samples.
struct test_export {
	const tegu::host* host;
	std::string format;
	int channels;
	FILE* file = nullptr;
};

void* open_encoder(const tegu::host* host, const tegu_export* request) {
	std::wstring path(size_t(MultiByteToWideChar(CP_UTF8, 0, request->path, -1, nullptr, 0)), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, request->path, -1, path.data(), int(path.size()));
	FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) {
		host->error("the test encoder can't write the file");
		return nullptr;
	}
	return new test_export{host, request->format, request->channels, file};
}

int encode(void* state, const float* samples, uint32_t frames) {
	auto* e = static_cast<test_export*>(state);
	if (frames > 0 && e->format == "tegucrash")
		crash();
	if (frames > 0 && e->format == "tegufail") {
		e->host->error("the test encoder says no");
		return TEGU_RESULT_ERROR;
	}
	if (frames == 0) {
		fclose(e->file);
		e->file = nullptr;
		return TEGU_RESULT_OK;
	}
	fwrite(samples, sizeof(float), size_t(frames) * size_t(e->channels), e->file);
	return TEGU_RESULT_OK;
}

void close_encoder(void* state) {
	auto* e = static_cast<test_export*>(state);
	if (e->file)
		fclose(e->file);
	delete e;
}

const tegu_encoder* get_encoder() {
	static const tegu_encoder encoder = {open_encoder, encode, close_encoder};
	return &encoder;
}

constexpr tegu::encoder_quality float_quality[] = {{tegu::msg::bit_depth, 32}};
constexpr tegu::encoder_format test_formats[] = {
	{"teguraw", "Tegu raw", "tgraw", float_quality, 0, {}, 2, false, false},
	{"tegucrash", "Tegu crash", "tgcrash", float_quality, 0, {}, 2, false, false},
	{"tegufail", "Tegu fail", "tgfail", float_quality, 0, {}, 2, false, false},
};

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, read_audio, read_video, seek, select_audio_track, set_repeat, settings_changed,
		GetEnvironmentVariableA("TEGU_TEST_NO_SEEK_MODE", nullptr, 0) ? nullptr : set_seek_mode};
	return &plugin;
}

}

TEGU_DEFINE_PLUGIN("Tegu test plugin", "1.0")
TEGU_PLAYS_FILES("tegutest|tgt", 10, get_plugin, TEGU_PATTERN(0, "TEGUTEST"))
TEGU_ENCODES(get_encoder, test_formats)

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
