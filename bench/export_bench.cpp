// How long exporting a long file takes, and digests of exports of the test media that an export test
// compares later exports with. The FFmpeg plugin in the plugins folder next to this program reads and
// writes the files, in processes that run this program.
//
//   tegu_export_bench                                         times exports of ten minutes of audio
//   tegu_export_bench --reference <tests/media> <file.json>   writes the digests

#include "export/audio_export.hpp"
#include "export/plugin_pcm_source.hpp"
#include "plugins/plugin_host.hpp"
#include "support/bundled_plugins.hpp"
#include "support/sample_digest.hpp"
#include "support/temporary_folder.hpp"

#include <nlohmann/json.hpp>

#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <fstream>
#include <numbers>

using namespace tegu;

namespace {

std::vector<export_format> formats;

// Exports the file to the format at its default quality, at the file's rate and channels
export_result export_with(const std::filesystem::path& from, const export_format& format, const std::filesystem::path& to) {
	std::string error;
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	if (plugins.empty())
		return {export_status::failed, "no FFmpeg plugin"};
	std::unique_ptr<pcm_source> source = plugin_pcm_source::open(test::executable_path(), plugins.front(), {}, from.wstring(), 0, -1, error);
	if (!source)
		return {export_status::failed, error};
	export_progress progress;
	return export_audio(*source, {format, format.format.default_quality}, to, progress);
}

int write_reference(const std::filesystem::path& media, const std::filesystem::path& out) {
	test::temporary_folder folder;
	nlohmann::json reference = nlohmann::json::array();
	for (const auto& entry : std::filesystem::directory_iterator(media)) {
		for (const export_format& format : formats) {
			const std::string& id = format.format.id;
			std::filesystem::path target = folder.path / (entry.path().stem().wstring() + file_extension(format.format));
			export_result result = export_with(entry.path(), format, target);
			std::string error = result.error;
			std::optional<test::decoded_audio> back = result.status == export_status::done ? test::decode_with_ffmpeg_plugin(target, error) : std::nullopt;
			if (!back) {
				std::fprintf(stderr, "%ls to %s: %s\n", entry.path().filename().c_str(), id.c_str(), error.c_str());
				continue;
			}
			std::string title;
			for (const auto& [key, value] : back->metadata.tags) {
				if (_stricmp(key.c_str(), "title") == 0)
					title = value;
			}
			reference.push_back({{"file", entry.path().filename().string()}, {"format", id}, {"hash", std::to_string(test::sample_digest(back->samples))}, {"samples", back->samples.size()},
				{"sample_rate", back->format.sample_rate}, {"channels", back->format.channels}, {"title", title}});
		}
	}
	std::ofstream(out) << reference.dump(1, '\t') << '\n';
	std::printf("%zu exports\n", reference.size());
	return 0;
}

// Ten minutes of a stereo tone as a 16-bit WAV file
void write_long_file(const std::filesystem::path& path) {
	constexpr uint32_t rate = 44100, seconds = 600, channels = 2;
	uint32_t data_bytes = rate * seconds * channels * 2;
	std::ofstream file(path, std::ios::binary);
	auto u32 = [&](uint32_t v) { file.write(reinterpret_cast<const char*>(&v), 4); };
	auto u16 = [&](uint16_t v) { file.write(reinterpret_cast<const char*>(&v), 2); };
	file.write("RIFF", 4), u32(36 + data_bytes), file.write("WAVEfmt ", 8), u32(16), u16(1), u16(channels), u32(rate), u32(rate * channels * 2), u16(channels * 2), u16(16), file.write("data", 4), u32(data_bytes);
	std::vector<int16_t> block(rate * channels);
	for (uint32_t s = 0; s < seconds; s++) {
		for (uint32_t i = 0; i < rate; i++) {
			double t = double(s * rate + i) / rate;
			block[i * 2] = int16_t(16000 * std::sin(2 * std::numbers::pi * 440 * t));
			block[i * 2 + 1] = int16_t(16000 * std::sin(2 * std::numbers::pi * 660 * t));
		}
		file.write(reinterpret_cast<const char*>(block.data()), std::streamsize(block.size() * 2));
	}
}

int time_exports() {
	test::temporary_folder folder;
	std::filesystem::path long_file = folder.path / L"long.wav";
	write_long_file(long_file);
	for (const char* id : {"wav", "flac", "mp3", "opus", "aac"}) {
		const export_format& format = test::format_of(formats, id);
		double best = 1e9;
		for (int run = 0; run < 3; run++) {
			auto start = std::chrono::steady_clock::now();
			export_result result = export_with(long_file, format, folder.path / (L"out" + file_extension(format.format)));
			double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			if (result.status != export_status::done) {
				std::fprintf(stderr, "%s: %s\n", id, result.error.c_str());
				return 1;
			}
			best = std::min(best, ms);
		}
		std::printf("10 minutes of stereo to %-5s %8.0f ms\n", id, best);
	}
	return 0;
}

}

int wmain(int argc, wchar_t** argv) {
	if (argc >= 2 && std::wcscmp(argv[1], plugin_host_argument) == 0)
		return run_plugin_host(argc - 2, argv + 2);
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return 1;
	formats = test::ffmpeg_export_formats();
	int result = argc == 4 && std::wcscmp(argv[1], L"--reference") == 0 ? write_reference(argv[2], argv[3]) : time_exports();
	CoUninitialize();
	return result;
}
