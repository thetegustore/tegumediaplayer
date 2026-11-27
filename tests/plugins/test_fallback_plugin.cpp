// A plugin for the tests that tries any file. It lists the extension fbk and opens every file as
// silence of one second.

#include <tegu/plugin.h>

namespace {

void* open(const tegu::host*, const char*, tegu_media* media) {
	media->duration = 1.0;
	media->sample_rate = 48000;
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	return media;
}

void close(void*) {}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
	return &plugin;
}

}

TEGU_DEFINE_PLUGIN("Tegu test fallback plugin", "1.0")
TEGU_PLAYS_ANY_FILE("fbk", 5, get_plugin)
