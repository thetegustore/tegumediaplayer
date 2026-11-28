// The video formats a plugin gives, and what its frames carry: each format shows the test picture
// through the renderer, the frame_info values reach the renderer's color description, the rotation
// reaches the session, and media records of other versions read. The plugin process is this program,
// run with plugin_host_argument, and the window stays hidden.
//
//   plugin_video_test <folder holding tegu_test_plugin.dll>

#include "plugins/plugin_catalog.hpp"
#include "plugins/plugin_host.hpp"
#include "plugins/plugin_media_info.hpp"
#include "plugins/plugin_source.hpp"
#include "util/png_file.hpp"
#include "video/renderer.hpp"

#include "support/check.hpp"
#include "support/device_host.hpp"
#include "support/plugin_host_process.hpp"
#include "support/run.hpp"
#include "support/temporary_folder.hpp"
#include "support/wait.hpp"

#include <tegu/message.h>

#include <windows.h>
#include <objbase.h>

#include <cmath>
#include <cstdio>
#include <cwchar>
#include <thread>

using namespace tegu;

namespace {

std::filesystem::path plugin_folder;

// The test plugin's picture: four bands of these colors, each a quarter of the width
struct color {
	int red, green, blue;
};
constexpr color bands[4] = {{200, 50, 50}, {50, 200, 50}, {50, 50, 200}, {128, 128, 128}};
constexpr int picture_width = 64;
constexpr int picture_height = 36;

// A file of the test plugin playing in its process, read on a thread of its own, with a hidden
// window and a renderer that shows its frames
struct fixture {
	test::temporary_folder folder;
	HWND window = nullptr;
	renderer r;
	test::device_host host;
	std::unique_ptr<session> s;
	std::unique_ptr<plugin_process> process;
	std::unique_ptr<plugin_source> source;
	std::thread reader;

	explicit fixture(const char* mode) {
		window = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		CHECK(r.create(window));
		host.set_device(r.device());

		std::filesystem::path path = folder.path / L"file.tegutest";
		test::write_text(path, std::string("TEGUTEST ") + mode);
		wchar_t executable[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, executable, MAX_PATH);
		s = std::make_unique<session>(path.wstring(), 0, std::vector<std::string>{}, nullptr);
		process = std::make_unique<plugin_process>(executable, plugin_folder / L"tegu_test_plugin.dll", plugin_timeouts{});
		source = std::make_unique<plugin_source>(*s, host, *process, "Tegu test plugin");
		reader = std::thread([this] { source->run(); });
	}

	~fixture() {
		s->abort = true;
		source->abort();
		s->request_cv.notify_all();
		reader.join();
		r.clear();
		DestroyWindow(window);
	}

	// Takes the next frame of the stream from the queue and shows it in the renderer. Returns the
	// frame's number, or -1 once the stream has ended.
	int show_next_frame() {
		for (;;) {
			// The source queues the last frame before it marks the stream finished
			CHECK(test::wait_until([&] { return s->video_frames.peek() || s->video_finished == s->video_serial; }));
			auto* f = s->video_frames.peek();
			if (!f)
				return -1;
			int number = int(std::lround(f->pts * 25));
			bool current = f->serial == s->video_serial;
			if (current)
				r.upload(f->frame, s->rotation);
			s->video_frames.pop();
			if (current)
				return number;
		}
	}

	// The picture the renderer shows, in the window's size
	pixel_image shown() {
		std::wstring path = (folder.path / L"shown.png").wstring();
		CHECK(r.save_frame(path.c_str()));
		return read_png(path.c_str());
	}
};

int channel(uint32_t pixel, int shift) {
	return int((pixel >> shift) & 0xff);
}

// Whether the middle of each band of the picture is the band's color, to within the tolerance of
// each channel
bool shows_the_picture(const pixel_image& image, int tolerance, const char* mode) {
	if (image.width != picture_width || image.height != picture_height) {
		std::fprintf(stderr, "%s: the picture is %dx%d\n", mode, image.width, image.height);
		return false;
	}
	bool matches = true;
	for (int band = 0; band < 4; band++) {
		int x = band * picture_width / 4 + picture_width / 8;
		uint32_t pixel = image.pixels[size_t(picture_height / 2) * size_t(image.width) + size_t(x)];
		const color& c = bands[band];
		if (std::abs(channel(pixel, 16) - c.red) > tolerance || std::abs(channel(pixel, 8) - c.green) > tolerance || std::abs(channel(pixel, 0) - c.blue) > tolerance) {
			std::fprintf(stderr, "%s: band %d shows (%d, %d, %d), not (%d, %d, %d)\n", mode, band, channel(pixel, 16), channel(pixel, 8), channel(pixel, 0), c.red, c.green, c.blue);
			matches = false;
		}
	}
	return matches;
}

struct format_case {
	const char* mode;
	int tolerance; // of each 8-bit channel, for the rounding of the conversion from YUV
};

// Every format a plugin can give, besides the old formats of the same pixels
constexpr format_case format_cases[] = {
	{"bgra", 1},
	{"x2bgr10", 1},
	{"legacy_i420", 2},
	{"i420", 2},
	{"yuv444p", 2},
	{"yuv422p10", 1},
	{"yuv420p11", 1},
	{"yuv420p16", 1},
	{"yuv420p10_msb", 1},
	{"nv12", 2},
	{"p010", 1},
	{"p012", 1},
	{"p016", 1},
	{"gpu_nv12", 2},
	{"gpu_p010", 1},
	{"gpu_x2bgr10", 1},
};

void each_format_shows_the_test_picture() {
	for (const format_case& c : format_cases) {
		fixture f(c.mode);
		CHECK(f.show_next_frame() >= 0);
		CHECK(shows_the_picture(f.shown(), c.tolerance, c.mode));
	}
}

// The frames wait in the queue with their textures locked, and the renderer shows each one in turn
void gpu_frames_play_through_the_queue_to_the_end() {
	for (const char* mode : {"gpu_nv12", "gpu_p010"}) {
		fixture f(mode);
		int last = -1;
		for (int number = f.show_next_frame(); number >= 0; number = f.show_next_frame()) {
			CHECK(number == last + 1);
			last = number;
		}
		CHECK(last == 49);
	}
}

// A plugin's frame points at its texture, which it holds locked
void gpu_frames_are_the_plugins_textures() {
	fixture f("gpu_nv12");
	queued_frame<video_frame>* frame = nullptr;
	CHECK(test::wait_until([&] { return (frame = f.s->video_frames.peek()) != nullptr; }));
	CHECK(frame && frame->frame.format.gpu && frame->frame.texture && frame->frame.texture_lock);
	if (!frame || !frame->frame.texture)
		return;
	Microsoft::WRL::ComPtr<ID3D11Device> device;
	frame->frame.texture->GetDevice(&device);
	CHECK(device.Get() == f.r.device());
}

// The values come from the frame_info message posted with the first frame and with frame 25
void frame_info_reaches_the_color_description_of_its_frame() {
	fixture f("frame_info");
	int number;
	bool before_change = false, after_change = false;
	while ((number = f.show_next_frame()) >= 0) {
		const color_description& color = f.r.frame_color();
		chroma_transform top_left = chroma_siting(h273::chroma_location::top_left, 1, 1, {64, 36}, {32, 18});
		chroma_transform center = chroma_siting(h273::chroma_location::center, 1, 1, {64, 36}, {32, 18});
		if (number < 25) {
			// The content light level, which comes before the mastering display's peak
			CHECK(color.peak == 1000);
			CHECK(f.r.frame_chroma() == top_left);
			before_change = true;
		} else {
			CHECK(color.peak == 4000);
			CHECK(f.r.frame_chroma() == center);
			after_change = true;
		}
	}
	CHECK(before_change && after_change);
}

void frames_without_frame_info_have_no_peak_and_unspecified_siting() {
	fixture f("i420");
	CHECK(f.show_next_frame() >= 0);
	CHECK(f.r.frame_color().peak == 0);
	CHECK(f.r.frame_chroma() == chroma_siting(h273::chroma_location::unspecified, 1, 1, {64, 36}, {32, 18}));
}

void rotation_reaches_the_session() {
	fixture f("rotated");
	CHECK(test::wait_until([&] { return f.s->opened.load(); }));
	CHECK(f.s->rotation == 1);
}

// A frame shows at its display size, which pixels twice as wide make twice as wide
void wide_pixels_show_wider() {
	fixture f("wide_pixels");
	CHECK(f.show_next_frame() >= 0);
	pixel_image wide = f.shown();
	CHECK(wide.width == 2 * picture_width && wide.height == picture_height);
}

void a_file_without_rotation_has_none() {
	fixture f("tone");
	CHECK(test::wait_until([&] { return f.s->opened.load(); }));
	CHECK(f.s->rotation == 0);
}

// The media message of a plugin that knows only pixel_format, as the players before video_format
// read the plugin's
void a_media_record_with_only_pixel_format_reads() {
	message_writer w(msg::media);
	w.add_int(msg::media_field::width, 64);
	w.add_int(msg::media_field::height, 36);
	w.add_int(msg::media_field::pixel_format, TEGU_PIXELS_I420);
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m.has_value());
	if (!m)
		return;
	plugin_media media = read_plugin_media(m->fields);
	CHECK(media.format == video_format_of_pixel_format(TEGU_PIXELS_I420));
	CHECK(media.format.valid());
	CHECK(media.rotation == 0);
}

void the_video_format_replaces_pixel_format() {
	message_writer w(msg::media);
	w.add_int(msg::media_field::pixel_format, TEGU_PIXELS_BGRA);
	w.begin_record(msg::media_field::video_format);
	w.add_int(msg::video_format_field::layout, TEGU_LAYOUT_SEMIPLANAR);
	w.add_bool(msg::video_format_field::gpu, false);
	w.add_int(msg::video_format_field::bit_depth, 10);
	w.add_int(msg::video_format_field::bit_shift, 6);
	w.add_int(msg::video_format_field::chroma_shift_x, 1);
	w.add_int(msg::video_format_field::chroma_shift_y, 1);
	w.end_record();
	w.add_int(msg::media_field::rotation, 3);
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m.has_value());
	if (!m)
		return;
	plugin_media media = read_plugin_media(m->fields);
	CHECK(media.format.layout == TEGU_LAYOUT_SEMIPLANAR && !media.format.gpu);
	CHECK(media.format.depth == 10 && media.format.shift == 6 && media.format.chroma_shift_x == 1 && media.format.chroma_shift_y == 1);
	CHECK(media.format.valid());
	CHECK(media.rotation == 3);
}

void formats_the_player_doesnt_read_are_invalid() {
	video_format odd_depth;
	odd_depth.layout = TEGU_LAYOUT_PLANAR;
	odd_depth.depth = 17;
	CHECK(!odd_depth.valid());

	video_format planar_texture;
	planar_texture.layout = TEGU_LAYOUT_PLANAR;
	planar_texture.gpu = true;
	planar_texture.chroma_shift_x = planar_texture.chroma_shift_y = 1;
	CHECK(!planar_texture.valid());

	video_format unknown;
	unknown.layout = tegu_video_layout(99);
	CHECK(!unknown.valid());
	CHECK(!video_format().valid());
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return test::run_plugin_host(argc - 2, argv + 2);
	if (argc != 2) {
		std::fprintf(stderr, "usage: plugin_video_test <folder holding tegu_test_plugin.dll>\n");
		return 2;
	}
	plugin_folder = argv[1];
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return 1;

	const test::test_case tests[] = {
		{"each_format_shows_the_test_picture", each_format_shows_the_test_picture},
		{"gpu_frames_play_through_the_queue_to_the_end", gpu_frames_play_through_the_queue_to_the_end},
		{"gpu_frames_are_the_plugins_textures", gpu_frames_are_the_plugins_textures},
		{"frame_info_reaches_the_color_description_of_its_frame", frame_info_reaches_the_color_description_of_its_frame},
		{"frames_without_frame_info_have_no_peak_and_unspecified_siting", frames_without_frame_info_have_no_peak_and_unspecified_siting},
		{"rotation_reaches_the_session", rotation_reaches_the_session},
		{"wide_pixels_show_wider", wide_pixels_show_wider},
		{"a_file_without_rotation_has_none", a_file_without_rotation_has_none},
		{"a_media_record_with_only_pixel_format_reads", a_media_record_with_only_pixel_format_reads},
		{"the_video_format_replaces_pixel_format", the_video_format_replaces_pixel_format},
		{"formats_the_player_doesnt_read_are_invalid", formats_the_player_doesnt_read_are_invalid},
	};
	int result = test::run_tests(tests);
	CoUninitialize();
	return result;
}
