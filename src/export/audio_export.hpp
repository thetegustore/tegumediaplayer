#pragma once

#include "export/export_format.hpp"
#include "export/pcm_source.hpp"

#include <atomic>
#include <filesystem>
#include <string>

namespace tegu {

// What the user chose for an export
struct export_settings {
	const export_format* format = nullptr;
	size_t quality = 0;    // an index into the format's qualities
	int sample_rate = 0;   // in Hz, 0 for the source's
	int channels = 0;      // 0 for the source's

	bool operator==(const export_settings&) const = default;
};

// Shared between the export and the thread that watches it
struct export_progress {
	std::atomic<bool> cancel = false;
	std::atomic<double> fraction = 0; // of the source done, from 0 to 1, or NAN while its length is unknown
};

enum class export_status {
	done,
	canceled,
	failed,
};

struct export_result {
	export_status status = export_status::done;
	std::string error; // for a failure, in English
};

// Encodes the source to the file. The file is written under another name and replaces the target only
// when the export is done, so a canceled or failed export leaves no file and keeps an earlier one.
export_result export_audio(pcm_source& source, const export_settings& settings, const std::filesystem::path& path, export_progress& progress);

}
