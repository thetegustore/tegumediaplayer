#include "app/media_info/group_list.hpp"

#include "ui_strings.hpp"

#include <commctrl.h>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace tegu {

namespace {

// Group IDs start at 1, since 0 is no group in some list view messages
int group_id(size_t index) {
	return int(index) + 1;
}

std::wstring item_text(HWND list, int item, int column) {
	std::wstring text(256, L'\0');
	for (;;) {
		LVITEMW it = {};
		it.iSubItem = column;
		it.pszText = text.data();
		it.cchTextMax = int(text.size());
		auto length = size_t(SendMessageW(list, LVM_GETITEMTEXTW, WPARAM(item), reinterpret_cast<LPARAM>(&it)));
		if (length + 1 < text.size()) {
			text.resize(length);
			return text;
		}
		text.resize(text.size() * 2);
	}
}

int item_group(HWND list, int item) {
	LVITEMW it = {};
	it.mask = LVIF_GROUPID;
	it.iItem = item;
	ListView_GetItem(list, &it);
	return it.iGroupId;
}

std::wstring group_header(HWND list, int id) {
	wchar_t header[512] = {};
	LVGROUP group = {sizeof(group)};
	group.mask = LVGF_HEADER;
	group.pszHeader = header;
	group.cchHeader = int(std::size(header));
	ListView_GetGroupInfo(list, id, &group);
	return header;
}

bool set_clipboard_text(HWND owner, const std::wstring& text) {
	if (!OpenClipboard(owner))
		return false;
	EmptyClipboard();
	bool done = false;
	if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t))) {
		std::memcpy(GlobalLock(memory), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
		GlobalUnlock(memory);
		done = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
		if (!done)
			GlobalFree(memory);
	}
	CloseClipboard();
	return done;
}

}

void group_list::create(HWND window, int id) {
	INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES};
	InitCommonControlsEx(&controls);
	HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
	m_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, nullptr, WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER, 0, 0, 0, 0, window,
		reinterpret_cast<HMENU>(intptr_t(id)), instance, nullptr);
	if (!m_list)
		return;

	ListView_SetExtendedListViewStyle(m_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
	LVCOLUMNW column = {};
	column.mask = LVCF_TEXT;
	column.pszText = const_cast<wchar_t*>(ui_string(str::group_list::property_column).data());
	ListView_InsertColumn(m_list, 0, &column);
	column.pszText = const_cast<wchar_t*>(ui_string(str::group_list::value_column).data());
	ListView_InsertColumn(m_list, 1, &column);
	ListView_EnableGroupView(m_list, TRUE);
}

void group_list::layout(const RECT& area, HFONT font) {
	SendMessageW(m_list, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
	SetWindowPos(m_list, nullptr, area.left, area.top, std::max(0L, area.right - area.left), std::max(0L, area.bottom - area.top), SWP_NOZORDER | SWP_NOACTIVATE);
	ListView_SetColumnWidth(m_list, 1, LVSCW_AUTOSIZE_USEHEADER);
}

void group_list::set_groups(const std::vector<info_group>& groups) {
	int count = 0;
	for (const info_group& g : groups)
		count += int(g.fields.size());
	bool same_rows = ListView_GetItemCount(m_list) == count && ListView_GetGroupCount(m_list) == int(groups.size());
	for (int item = 0, g = 0; same_rows && g < int(groups.size()); g++) {
		for (const info_field& field : groups[size_t(g)].fields) {
			same_rows = same_rows && item_group(m_list, item) == group_id(size_t(g)) && item_text(m_list, item, 0) == field.name;
			item++;
		}
	}

	if (same_rows) {
		int item = 0;
		for (size_t g = 0; g < groups.size(); g++) {
			if (group_header(m_list, group_id(g)) != groups[g].title) {
				LVGROUP group = {sizeof(group)};
				group.mask = LVGF_HEADER;
				group.pszHeader = const_cast<wchar_t*>(groups[g].title.c_str());
				ListView_SetGroupInfo(m_list, group_id(g), &group);
			}
			for (const info_field& field : groups[g].fields) {
				if (item_text(m_list, item, 1) != field.value)
					ListView_SetItemText(m_list, item, 1, const_cast<wchar_t*>(field.value.c_str()));
				item++;
			}
		}
		return;
	}

	SendMessageW(m_list, WM_SETREDRAW, FALSE, 0);
	ListView_DeleteAllItems(m_list);
	ListView_RemoveAllGroups(m_list);
	int item = 0;
	for (size_t g = 0; g < groups.size(); g++) {
		LVGROUP group = {sizeof(group)};
		group.mask = LVGF_HEADER | LVGF_GROUPID;
		group.pszHeader = const_cast<wchar_t*>(groups[g].title.c_str());
		group.iGroupId = group_id(g);
		ListView_InsertGroup(m_list, -1, &group);
		for (const info_field& field : groups[g].fields) {
			LVITEMW it = {};
			it.mask = LVIF_TEXT | LVIF_GROUPID;
			it.iItem = item;
			it.iGroupId = group_id(g);
			it.pszText = const_cast<wchar_t*>(field.name.c_str());
			ListView_InsertItem(m_list, &it);
			ListView_SetItemText(m_list, item, 1, const_cast<wchar_t*>(field.value.c_str()));
			item++;
		}
	}

	// The names fit their column, and the values take the rest of the width
	ListView_SetColumnWidth(m_list, 0, LVSCW_AUTOSIZE_USEHEADER);
	ListView_SetColumnWidth(m_list, 1, LVSCW_AUTOSIZE_USEHEADER);
	SendMessageW(m_list, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(m_list, nullptr, TRUE);
}

std::wstring group_list::selected_text() const {
	// Each group's heading comes before its first chosen row, with a blank line between groups
	std::wstring text;
	int last_group = 0;
	for (int item = -1; (item = ListView_GetNextItem(m_list, item, LVNI_SELECTED)) >= 0;) {
		int group = item_group(m_list, item);
		if (group != last_group) {
			if (!text.empty())
				text += L"\r\n";
			text += group_header(m_list, group) + L"\r\n";
			last_group = group;
		}
		text += format_ui_string(str::group_list::copied_field, item_text(m_list, item, 0), item_text(m_list, item, 1)) + L"\r\n";
	}
	return text;
}

bool group_list::notify(const NMHDR& header, LRESULT& result) {
	if (header.hwndFrom != m_list)
		return false;

	switch (header.code) {
	case LVN_GETEMPTYMARKUP: {
		auto& markup = reinterpret_cast<NMLVEMPTYMARKUP&>(const_cast<NMHDR&>(header));
		markup.dwFlags = EMF_CENTERED;
		wcscpy_s(markup.szMarkup, ui_string(str::group_list::no_file).data());
		result = TRUE;
		return true;
	}
	case LVN_KEYDOWN: {
		const auto& key = reinterpret_cast<const NMLVKEYDOWN&>(header);
		if (GetKeyState(VK_CONTROL) >= 0)
			return false;
		if (key.wVKey == 'C') {
			if (std::wstring text = selected_text(); !text.empty())
				set_clipboard_text(GetParent(m_list), text);
		} else if (key.wVKey == 'A') {
			ListView_SetItemState(m_list, -1, LVIS_SELECTED, LVIS_SELECTED);
		} else {
			return false;
		}
		result = 0;
		return true;
	}
	}
	return false;
}

}
