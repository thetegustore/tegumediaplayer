#include "reference_audio.hpp"

#include "export/plugin_pcm_source.hpp"
#include "support/bundled_plugins.hpp"

#include <tegu/layouts.h>

#include <algorithm>

namespace tegu {

reference_audio decode_reference_audio(const std::wstring& path, double head_seconds, double tail_seconds) {
	reference_audio out;
	std::vector<plugin_description> plugins = test::ffmpeg_plugin();
	if (plugins.empty())
		return out;
	std::string error;
	std::unique_ptr<plugin_pcm_source> source = plugin_pcm_source::open(test::executable_path(), plugins.front(), {}, path, 0, -1, error);
	if (!source)
		return out;
	const pcm_source::format in = source->pcm_format();
	out.format = {in.sample_rate, in.channels, layouts::channel_mask(in.speakers)};

	size_t channels = size_t(out.format.channels);
	size_t head_values = size_t(head_seconds * out.format.sample_rate) * channels;
	size_t tail_values = size_t(tail_seconds * out.format.sample_rate) * channels;
	std::vector<float> chunk(4096 * channels);
	for (;;) {
		size_t read = 0;
		if (!source->read(chunk.data(), 4096, read) || read == 0)
			break;
		size_t count = read * channels;
		size_t to_head = std::min(count, head_values - std::min(head_values, out.head.size()));
		out.head.insert(out.head.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(to_head));
		out.tail.insert(out.tail.end(), chunk.begin(), chunk.begin() + std::ptrdiff_t(count));
		out.frames += int64_t(read);
		// Drop the oldest tail samples in large steps, not on every read
		if (out.tail.size() > 2 * tail_values) {
			size_t drop = out.tail.size() - tail_values;
			out.tail.erase(out.tail.begin(), out.tail.begin() + std::ptrdiff_t(drop));
		}
	}

	if (out.tail.size() > tail_values)
		out.tail.erase(out.tail.begin(), out.tail.end() - std::ptrdiff_t(tail_values));
	out.tail_start = out.frames - int64_t(out.tail.size() / channels);
	return out;
}

}
