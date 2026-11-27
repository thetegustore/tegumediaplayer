#include "export/export_format.hpp"

#include "util/utf8.hpp"

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace tegu {

namespace {

constexpr int usual_sample_rates[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000, 176400, 192000};

}

std::vector<export_format> export_formats(std::span<const plugin_description> plugins) {
	std::vector<export_format> formats;
	for (const plugin_description& plugin : plugins) {
		if (!plugin.has_role(msg::encodes))
			continue;
		for (const plugin_encoder_format& format : plugin.encoder_formats) {
			bool taken = std::ranges::any_of(formats, [&](const export_format& f) { return f.format.id == format.id; });
			if (!taken)
				formats.push_back({plugin, format, {}, {}});
		}
	}
	return formats;
}

std::wstring file_extension(const plugin_encoder_format& format) {
	return L"." + from_utf8(format.extension);
}

std::vector<int> export_sample_rates(const plugin_encoder_format& format) {
	std::vector<int> rates(std::begin(usual_sample_rates), std::end(usual_sample_rates));
	if (!format.sample_rates.empty())
		std::erase_if(rates, [&](int rate) { return std::ranges::find(format.sample_rates, rate) == format.sample_rates.end(); });
	return rates;
}

int export_sample_rate(const plugin_encoder_format& format, int asked, int source) {
	int want = asked > 0 ? asked : source;
	const std::vector<int>& rates = format.sample_rates;
	if (rates.empty() || std::ranges::find(rates, want) != rates.end())
		return want;
	return *std::ranges::min_element(rates, [&](int a, int b) { return std::abs(a - want) < std::abs(b - want); });
}

}
