#pragma once

#include "export/export_format.hpp"

namespace tegu {

// The formats, each defined in its own file
const export_format& wav_export_format();
const export_format& aiff_export_format();
const export_format& flac_export_format();
const export_format& alac_export_format();
const export_format& wavpack_export_format();
const export_format& mp3_export_format();
const export_format& vorbis_export_format();
const export_format& opus_export_format();
const export_format& aac_export_format();

}
