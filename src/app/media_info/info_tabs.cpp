#include "app/media_info/info_tabs.hpp"

namespace tegu {

std::vector<std::unique_ptr<info_tab>> make_info_tabs() {
	std::vector<std::unique_ptr<info_tab>> tabs;
	tabs.push_back(make_general_tab());
	tabs.push_back(make_metadata_tab());
	tabs.push_back(make_codec_tab());
	tabs.push_back(make_statistics_tab());
	return tabs;
}

}
