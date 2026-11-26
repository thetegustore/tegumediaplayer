#include "app/media_info/list_tab.hpp"

namespace tegu {

void list_tab::refresh(const media_snapshot& now) {
	m_list.set_groups(now.info ? m_groups(*now.info, now.stats) : std::vector<info_group>());
}

}
