// The plugins, what each does and whether it is on, and what files of each extension always open with

#include "app/options/options_pages.hpp"
#include "app/window_proc.hpp"
#include "plugins/file_handlers.hpp"
#include "ui_strings.hpp"
#include "util/utf8.hpp"

#include <commctrl.h>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace tegu {

namespace {

// Sizes in pixels at 96 DPI
constexpr int label_height = 20;
constexpr int gap = 10;
constexpr int button_width = 88;
constexpr int button_height = 26;
constexpr int name_width = 180;
constexpr int version_width = 70;
constexpr int roles_width = 130;
constexpr int extension_width = 90;

// What the plugin does, as the Roles column names it. A role of a newer player is left out.
std::wstring roles_text(const plugin_description& plugin) {
	namespace s = str::plugins_page;
	std::wstring text;
	for (int64_t kind : plugin.roles) {
		string_id name;
		switch (kind) {
		case msg::plays_files:
			name = s::input_role;
			break;
		case msg::visualizer:
			name = s::visualizer_role;
			break;
		case msg::encodes:
			name = s::encoder_role;
			break;
		default:
			continue;
		}
		if (!text.empty())
			text += ui_string(str::common::list_separator);
		text += ui_string(name);
	}
	return text;
}

void add_column(HWND list, int index, string_id title, int width) {
	LVCOLUMNW column = {};
	column.mask = LVCF_TEXT | LVCF_WIDTH;
	column.pszText = const_cast<wchar_t*>(ui_string(title).data());
	column.cx = width;
	ListView_InsertColumn(list, index, &column);
}

void add_row(HWND list, LPARAM data, std::initializer_list<std::wstring> cells) {
	LVITEMW item = {};
	item.mask = LVIF_TEXT | LVIF_PARAM;
	item.iItem = ListView_GetItemCount(list);
	item.lParam = data;
	int column = 0;
	for (const std::wstring& cell : cells) {
		if (column == 0) {
			item.pszText = const_cast<wchar_t*>(cell.c_str());
			item.iItem = ListView_InsertItem(list, &item);
		} else {
			ListView_SetItemText(list, item.iItem, column, const_cast<wchar_t*>(cell.c_str()));
		}
		column++;
	}
}

LPARAM row_data(HWND list, int row) {
	LVITEMW item = {};
	item.mask = LVIF_PARAM;
	item.iItem = row;
	ListView_GetItem(list, &item);
	return item.lParam;
}

class plugins_page final : public options_page {
public:
	explicit plugins_page(std::span<const plugin_description> plugins) : m_plugins(plugins.begin(), plugins.end()) {}

	std::string_view id() const override { return "plugins"; }
	std::wstring_view title() const override { return ui_string(str::plugins_page::title); }

	void create(HWND window) override {
		m_window = window;
		INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES};
		InitCommonControlsEx(&controls);
		HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window, GWLP_HINSTANCE));
		auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex_style) {
			HWND c = CreateWindowExW(ex_style, cls, text, WS_CHILD | WS_CLIPSIBLINGS | style, 0, 0, 0, 0, window, nullptr, instance, nullptr);
			m_controls.push_back(c);
			return c;
		};
		namespace s = str::plugins_page;
		DWORD list_style = WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER;
		m_plugins_label = child(L"STATIC", ui_string(s::plugins_label).data(), SS_LEFT | SS_NOPREFIX, 0);
		m_plugin_list = child(WC_LISTVIEWW, nullptr, list_style, WS_EX_CLIENTEDGE);
		m_handlers_label = child(L"STATIC", ui_string(s::handlers_label).data(), SS_LEFT | SS_NOPREFIX, 0);
		m_handler_list = child(WC_LISTVIEWW, nullptr, list_style, WS_EX_CLIENTEDGE);
		m_forget = child(L"BUTTON", ui_string(s::forget).data(), WS_TABSTOP, 0);

		ListView_SetExtendedListViewStyle(m_plugin_list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
		ListView_SetExtendedListViewStyle(m_handler_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
		add_column(m_plugin_list, 0, s::name_column, name_width);
		add_column(m_plugin_list, 1, s::version_column, version_width);
		add_column(m_plugin_list, 2, s::roles_column, roles_width);
		add_column(m_plugin_list, 3, s::formats_column, name_width);
		add_column(m_handler_list, 0, s::files_column, extension_width);
		add_column(m_handler_list, 1, s::open_with_column, name_width);
	}

	// The lists fill the area, so the page never scrolls
	int layout(const RECT& area, HFONT font) override {
		auto px = [&](int pixels) { return dpi_scale(m_window, pixels); };
		LOGFONTW spec = {};
		GetObjectW(font, sizeof(spec), &spec);
		if (font != m_font || std::memcmp(&spec, &m_font_spec, sizeof(spec)) != 0) {
			for (HWND c : m_controls)
				SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
			m_font = font;
			m_font_spec = spec;
		}

		HDWP defer = BeginDeferWindowPos(int(m_controls.size()));
		auto place = [&](HWND c, int x, int y, int w, int h) {
			w = std::max(0, w);
			h = std::max(0, h);
			constexpr UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
			if (defer)
				defer = DeferWindowPos(defer, c, nullptr, x, y, w, h, flags);
			if (!defer)
				SetWindowPos(c, nullptr, x, y, w, h, flags);
		};

		// The plugins over the top half, the remembered files under them, and Forget under those
		int width = area.right - area.left;
		int lists_height = (area.bottom - area.top) - 2 * px(label_height) - px(gap) - px(gap / 2) - px(button_height);
		int y = area.top;
		place(m_plugins_label, area.left, y, width, px(label_height));
		y += px(label_height);
		place(m_plugin_list, area.left, y, width, lists_height / 2);
		y += lists_height / 2 + px(gap);
		place(m_handlers_label, area.left, y, width, px(label_height));
		y += px(label_height);
		place(m_handler_list, area.left, y, width, lists_height - lists_height / 2);
		y += lists_height - lists_height / 2 + px(gap / 2);
		place(m_forget, area.right - px(button_width), y, px(button_width), px(button_height));
		if (defer)
			EndDeferWindowPos(defer);
		ListView_SetColumnWidth(m_plugin_list, 3, LVSCW_AUTOSIZE_USEHEADER);
		ListView_SetColumnWidth(m_handler_list, 1, LVSCW_AUTOSIZE_USEHEADER);
		return area.bottom;
	}

	void show(bool visible) override {
		for (HWND c : m_controls)
			ShowWindow(c, visible ? SW_SHOWNA : SW_HIDE);
	}

	void load(const settings& values) override {
		ListView_DeleteAllItems(m_plugin_list);
		for (size_t i = 0; i < m_plugins.size(); i++) {
			const plugin_description& plugin = m_plugins[i];
			std::wstring formats;
			for (const std::string& extension : plugin.extensions) {
				if (!formats.empty())
					formats += ui_string(str::common::list_separator);
				formats += from_utf8(extension);
			}
			add_row(m_plugin_list, LPARAM(i), {from_utf8(plugin.name), from_utf8(plugin.version), roles_text(plugin), formats});
			bool disabled = std::find(values.disabled_plugins.begin(), values.disabled_plugins.end(), plugin_id(plugin)) != values.disabled_plugins.end();
			ListView_SetCheckState(m_plugin_list, int(i), !disabled);
		}

		m_remembered = values.file_handlers;
		ListView_DeleteAllItems(m_handler_list);
		for (size_t i = 0; i < m_remembered.size(); i++) {
			const remembered_handler& r = m_remembered[i];
			std::wstring files = r.extension.empty() ? std::wstring(ui_string(str::plugins_page::without_extension)) : L"." + from_utf8(r.extension);
			add_row(m_handler_list, LPARAM(i), {files, from_utf8(handler_name(r.handler, m_plugins))});
		}
	}

	void store(settings& values) const override {
		// Plugins the player didn't find keep whether they were turned off
		std::vector<std::string> disabled;
		for (const std::string& id : values.disabled_plugins) {
			if (std::none_of(m_plugins.begin(), m_plugins.end(), [&](const plugin_description& p) { return plugin_id(p) == id; }))
				disabled.push_back(id);
		}
		for (int row = 0; row < ListView_GetItemCount(m_plugin_list); row++) {
			if (!ListView_GetCheckState(m_plugin_list, row))
				disabled.push_back(plugin_id(m_plugins[size_t(row_data(m_plugin_list, row))]));
		}
		values.disabled_plugins = std::move(disabled);

		values.file_handlers.clear();
		for (int row = 0; row < ListView_GetItemCount(m_handler_list); row++)
			values.file_handlers.push_back(m_remembered[size_t(row_data(m_handler_list, row))]);
	}

	bool command(HWND control, UINT code) override {
		if (control != m_forget || code != BN_CLICKED)
			return false;
		int row = ListView_GetNextItem(m_handler_list, -1, LVNI_SELECTED);
		if (row >= 0)
			ListView_DeleteItem(m_handler_list, row);
		return true;
	}

	bool notify(const NMHDR& header, LRESULT& result, bool& changed) override {
		if (header.hwndFrom != m_plugin_list && header.hwndFrom != m_handler_list)
			return false;
		if (header.code == LVN_GETEMPTYMARKUP) {
			auto& markup = reinterpret_cast<NMLVEMPTYMARKUP&>(const_cast<NMHDR&>(header));
			markup.dwFlags = EMF_CENTERED;
			wcscpy_s(markup.szMarkup, ui_string(header.hwndFrom == m_plugin_list ? str::plugins_page::no_plugins : str::plugins_page::no_handlers).data());
			result = TRUE;
			return true;
		}

		// Ticking or clearing a check box changes the state image
		if (header.hwndFrom == m_plugin_list && header.code == LVN_ITEMCHANGED) {
			const auto& item = reinterpret_cast<const NMLISTVIEW&>(header);
			if ((item.uChanged & LVIF_STATE) && ((item.uNewState ^ item.uOldState) & LVIS_STATEIMAGEMASK)) {
				changed = true;
				result = 0;
				return true;
			}
		}
		return false;
	}

private:
	std::vector<plugin_description> m_plugins;
	std::vector<remembered_handler> m_remembered; // as loaded, which the rows of the list point into
	HWND m_window = nullptr;
	HFONT m_font = nullptr;
	LOGFONTW m_font_spec = {};
	std::vector<HWND> m_controls;
	HWND m_plugins_label = nullptr;
	HWND m_plugin_list = nullptr;
	HWND m_handlers_label = nullptr;
	HWND m_handler_list = nullptr;
	HWND m_forget = nullptr;
};

}

std::unique_ptr<options_page> make_plugins_page(std::span<const plugin_description> plugins) {
	return std::make_unique<plugins_page>(plugins);
}

}
