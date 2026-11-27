#pragma once

#include "plugins/plugin_catalog.hpp"

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace tegu {

// A file format the export offers, which a plugin's encoder writes in the plugin's own process
struct export_format {
	plugin_description plugin;
	plugin_encoder_format format;
	std::vector<std::string> settings;     // the values of the plugin's settings, in the order it declares them
	std::filesystem::path host_executable; // that the plugin's process runs
};

// The formats the plugins' encoder roles declare, in the plugins' order. A format ID that an earlier
// plugin declares stays that plugin's.
std::vector<export_format> export_formats(std::span<const plugin_description> plugins);

// The format's file extension with its dot
std::wstring file_extension(const plugin_encoder_format& format);

// The sample rates in Hz the export offers for the format: the usual rates that it takes
std::vector<int> export_sample_rates(const plugin_encoder_format& format);

// The rate an export writes: the one asked for, or else the source's, or the nearest the format takes
int export_sample_rate(const plugin_encoder_format& format, int asked, int source);

}
