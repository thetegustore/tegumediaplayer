// A plugin for the tests that imports a DLL from its own folder. It opens files of the extension
// tgdep as a second of silence titled with the text the DLL gives.

#include <tegu/plugin.h>

extern "C" __declspec(dllimport) const char* tegu_test_dependency_text();

namespace {

void* open(const tegu::host* host, const char*, tegu_media* media) {
	media->duration = 1.0;
	media->sample_rate = 48000;
	media->channels = 2;
	media->speakers = tegu::layouts::stereo.data();
	host->info(tegu::msg::tag_group, "Title", tegu_test_dependency_text());
	return media;
}

void close(void*) {}

const tegu_plugin* get_plugin() {
	static const tegu_plugin plugin = {open, close, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
	return &plugin;
}

}

TEGU_DEFINE_PLUGIN("Tegu test dependent plugin", "1.0")
TEGU_PLAYS_FILES("tgdep", 5, get_plugin)
