#pragma once

#include "app/media_info/group_list.hpp"
#include "app/media_info/info_tabs.hpp"

namespace tegu {

// A tab that shows the groups a function makes of the file and its statistics in a group_list
class list_tab final : public info_tab {
public:
	using groups_function = std::vector<info_group> (*)(const media_info& info, const playback_statistics& stats);

	list_tab(info_tab_id id, std::wstring_view title, int list_id, groups_function groups)
		: m_id(id), m_title(title), m_list_id(list_id), m_groups(groups) {}

	info_tab_id id() const override { return m_id; }
	std::wstring_view title() const override { return m_title; }
	void create(HWND window) override { m_list.create(window, m_list_id); }
	void layout(const RECT& area, HFONT font) override { m_list.layout(area, font); }
	void show(bool visible) override { ShowWindow(m_list.hwnd(), visible ? SW_SHOW : SW_HIDE); }
	HWND focus() const override { return m_list.hwnd(); }
	void refresh(const media_snapshot& now) override;
	bool notify(const NMHDR& header, LRESULT& result) override { return m_list.notify(header, result); }

private:
	info_tab_id m_id;
	std::wstring_view m_title;
	int m_list_id;
	groups_function m_groups;
	group_list m_list;
};

}
