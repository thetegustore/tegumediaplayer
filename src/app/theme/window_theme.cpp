#include "app/theme/window_theme.hpp"

#include "app/gdi.hpp"
#include "app/theme/dark_mode.hpp"

#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>

#include <iterator>
#include <string>

namespace tegu {

namespace {

// Each kind of control has its own subclass procedure, so they share the ID
constexpr UINT_PTR subclass_id = 1;

std::wstring class_of(HWND control) {
	wchar_t name[64] = {};
	GetClassNameW(control, name, int(std::size(name)));
	return name;
}

bool is_check_or_radio(HWND button) {
	switch (GetWindowLongW(button, GWL_STYLE) & BS_TYPEMASK) {
	case BS_CHECKBOX:
	case BS_AUTOCHECKBOX:
	case BS_3STATE:
	case BS_AUTO3STATE:
	case BS_RADIOBUTTON:
	case BS_AUTORADIOBUTTON:
		return true;
	default:
		return false;
	}
}

// Draws r offscreen with the target's font and copies it in one step, so custom-painted dark controls
// never flash blank between filling their background and drawing their content. Without a buffer,
// it draws straight to the target.
template <class Paint>
void paint_buffered(HDC target, const RECT& r, Paint paint) {
	HDC buffer = nullptr;
	HPAINTBUFFER paint_buffer = BeginBufferedPaint(target, &r, BPBF_COMPATIBLEBITMAP, nullptr, &buffer);
	if (!paint_buffer) {
		paint(target);
		return;
	}
	HGDIOBJ old_font = SelectObject(buffer, GetCurrentObject(target, OBJ_FONT));
	paint(buffer);
	SelectObject(buffer, old_font);
	EndBufferedPaint(paint_buffer, TRUE);
}

// Paints a control with the function in the dark mode, for WM_PAINT and for WM_PRINTCLIENT, which
// printing the window sends. Returns false in the light mode and for other messages.
template <class Paint>
bool paint_dark(HWND control, UINT msg, WPARAM wp, const palette& colors, Paint paint) {
	if (!colors.dark)
		return false;
	if (msg == WM_PRINTCLIENT) {
		paint(reinterpret_cast<HDC>(wp));
		return true;
	}
	if (msg != WM_PAINT)
		return false;
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(control, &ps);
	paint(dc);
	EndPaint(control, &ps);
	return true;
}

// A tab control has no dark visual style, so in the dark mode its tabs are drawn here
void paint_tabs(HWND tab, HDC dc, const palette& colors) {
	RECT client;
	GetClientRect(tab, &client);
	paint_buffered(dc, client, [&](HDC buf) {
		fill(buf, client, colors.face);
		HGDIOBJ old_font = SelectObject(buf, reinterpret_cast<HFONT>(SendMessageW(tab, WM_GETFONT, 0, 0)));
		SetBkMode(buf, TRANSPARENT);
		int chosen = TabCtrl_GetCurSel(tab);
		for (int i = 0; i < TabCtrl_GetItemCount(tab); i++) {
			RECT r;
			TabCtrl_GetItemRect(tab, i, &r);
			if (i == chosen)
				InflateRect(&r, 0, 2);
			fill(buf, r, colors.border);
			RECT inside = {r.left + 1, r.top + 1, r.right - 1, r.bottom - (i == chosen ? 0 : 1)};
			fill(buf, inside, i == chosen ? colors.field : colors.face);

			wchar_t text[128] = {};
			TCITEMW item = {};
			item.mask = TCIF_TEXT;
			item.pszText = text;
			item.cchTextMax = int(std::size(text));
			TabCtrl_GetItem(tab, i, &item);
			SetTextColor(buf, colors.text);
			DrawTextW(buf, text, -1, &inside, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		}
		SelectObject(buf, old_font);
	});
}

LRESULT CALLBACK tab_proc(HWND tab, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
	const palette& colors = reinterpret_cast<const window_theme*>(ref)->colors();
	if (msg == WM_ERASEBKGND && colors.dark)
		return 1;
	if (paint_dark(tab, msg, wp, colors, [&](HDC dc) { paint_tabs(tab, dc, colors); }))
		return 0;
	if (msg == WM_NCDESTROY)
		RemoveWindowSubclass(tab, tab_proc, id);
	return DefSubclassProc(tab, msg, wp, lp);
}

// Checkboxes and radio buttons paint their whole rectangle in draw_check_or_radio, so erasing
// their background first in the dark mode only flashes them blank before WM_PAINT
LRESULT CALLBACK check_proc(HWND button, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
	const palette& colors = reinterpret_cast<const window_theme*>(ref)->colors();
	if (msg == WM_ERASEBKGND && colors.dark)
		return 1;
	if (msg == WM_NCDESTROY)
		RemoveWindowSubclass(button, check_proc, id);
	return DefSubclassProc(button, msg, wp, lp);
}

// Windows draws disabled static text embossed, whatever color the window asks for, so in the dark
// mode disabled text is drawn here in gray
LRESULT CALLBACK static_proc(HWND label, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
	const palette& colors = reinterpret_cast<const window_theme*>(ref)->colors();
	if (!IsWindowEnabled(label)) {
		if (msg == WM_ERASEBKGND && colors.dark)
			return 1;
		bool painted = paint_dark(label, msg, wp, colors, [&](HDC dc) {
			RECT client;
			GetClientRect(label, &client);
			paint_buffered(dc, client, [&](HDC buf) {
				fill(buf, client, colors.face);
				LONG style = GetWindowLongW(label, GWL_STYLE);
				UINT format = (style & SS_CENTERIMAGE) ? DT_VCENTER | DT_SINGLELINE : DT_WORDBREAK;
				format |= (style & SS_TYPEMASK) == SS_CENTER ? DT_CENTER : (style & SS_TYPEMASK) == SS_RIGHT ? DT_RIGHT : DT_LEFT;
				format |= (style & SS_NOPREFIX) ? DT_NOPREFIX : 0;
				wchar_t text[256] = {};
				GetWindowTextW(label, text, int(std::size(text)));
				HGDIOBJ old_font = SelectObject(buf, reinterpret_cast<HFONT>(SendMessageW(label, WM_GETFONT, 0, 0)));
				SetBkMode(buf, TRANSPARENT);
				SetTextColor(buf, colors.gray_text);
				DrawTextW(buf, text, -1, &client, format);
				SelectObject(buf, old_font);
			});
		});
		if (painted)
			return 0;
	}
	if (msg == WM_NCDESTROY)
		RemoveWindowSubclass(label, static_proc, id);
	return DefSubclassProc(label, msg, wp, lp);
}

// The dark style of a list view's header draws its text dark on dark, and the header tells the
// list view, its parent, before it draws each item
LRESULT CALLBACK list_proc(HWND list, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
	const palette& colors = reinterpret_cast<const window_theme*>(ref)->colors();
	if (msg == WM_NOTIFY && colors.dark) {
		auto* draw = reinterpret_cast<NMCUSTOMDRAW*>(lp);
		if (draw->hdr.hwndFrom == ListView_GetHeader(list) && draw->hdr.code == NM_CUSTOMDRAW) {
			if (draw->dwDrawStage == CDDS_PREPAINT)
				return CDRF_NOTIFYITEMDRAW;
			if (draw->dwDrawStage == CDDS_ITEMPREPAINT)
				SetTextColor(draw->hdc, colors.text);
			return CDRF_DODEFAULT;
		}
	}
	if (msg == WM_NCDESTROY)
		RemoveWindowSubclass(list, list_proc, id);
	return DefSubclassProc(list, msg, wp, lp);
}

// The box and the text of a checkbox or a radio button in the dark mode, where Windows draws the
// text black whatever color the window asks for
LRESULT draw_check_or_radio(const NMCUSTOMDRAW& draw, const palette& colors) {
	if (draw.dwDrawStage != CDDS_PREPAINT)
		return CDRF_DODEFAULT;
	HWND button = draw.hdr.hwndFrom;
	HTHEME theme = OpenThemeData(button, L"Button");
	if (!theme)
		return CDRF_DODEFAULT;

	LONG type = GetWindowLongW(button, GWL_STYLE) & BS_TYPEMASK;
	bool radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
	bool checked = SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
	bool enabled = IsWindowEnabled(button);
	int look = !enabled ? 3 : (draw.uItemState & CDIS_SELECTED) ? 2 : (draw.uItemState & CDIS_HOT) ? 1 : 0;
	int part = radio ? BP_RADIOBUTTON : BP_CHECKBOX;
	int state = (radio ? RBS_UNCHECKEDNORMAL : CBS_UNCHECKEDNORMAL) + (checked ? 4 : 0) + look;

	paint_buffered(draw.hdc, draw.rc, [&](HDC buf) {
		fill(buf, draw.rc, colors.face);
		SIZE glyph = {};
		GetThemePartSize(theme, buf, part, state, nullptr, TS_DRAW, &glyph);
		int top = (draw.rc.top + draw.rc.bottom - glyph.cy) / 2;
		RECT box = {draw.rc.left, top, draw.rc.left + glyph.cx, top + glyph.cy};
		DrawThemeBackground(theme, buf, part, state, &box, nullptr);

		wchar_t text[256] = {};
		GetWindowTextW(button, text, int(std::size(text)));
		RECT label = {box.right + glyph.cx / 3, draw.rc.top, draw.rc.right, draw.rc.bottom};
		SetBkMode(buf, TRANSPARENT);
		SetTextColor(buf, enabled ? colors.text : colors.gray_text);
		UINT format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | ((draw.uItemState & CDIS_SHOWKEYBOARDCUES) ? 0 : DT_HIDEPREFIX);
		DrawTextW(buf, text, -1, &label, format);
		if (draw.uItemState & CDIS_FOCUS) {
			RECT measured = label;
			DrawTextW(buf, text, -1, &measured, format | DT_CALCRECT);
			int height = measured.bottom - measured.top;
			measured.top = label.top + (label.bottom - label.top - height) / 2;
			measured.bottom = measured.top + height;
			InflateRect(&measured, 1, 1);
			DrawFocusRect(buf, &measured);
		}
	});
	CloseThemeData(theme);
	return CDRF_SKIPDEFAULT;
}

// A list view's group headings, which the dark style draws dark blue on dark. The list view asks
// about the groups once the window asks to hear about the items.
LRESULT draw_list_group(NMLVCUSTOMDRAW& draw, const palette& colors) {
	if (draw.nmcd.dwDrawStage != CDDS_PREPAINT)
		return CDRF_DODEFAULT;
	if (draw.dwItemType != LVCDI_GROUP)
		return CDRF_NOTIFYITEMDRAW;

	HWND list = draw.nmcd.hdr.hwndFrom;
	wchar_t text[256] = {};
	LVGROUP group = {sizeof(group)};
	group.mask = LVGF_HEADER;
	group.pszHeader = text;
	group.cchHeader = int(std::size(text));
	ListView_GetGroupInfo(list, int(draw.nmcd.dwItemSpec), &group);

	HDC dc = draw.nmcd.hdc;
	RECT r = draw.rcText;
	paint_buffered(dc, r, [&](HDC buf) {
		fill(buf, r, colors.field);
		HGDIOBJ old_font = SelectObject(buf, reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0)));
		SetBkMode(buf, TRANSPARENT);
		SetTextColor(buf, colors.text);
		RECT measured = r;
		DrawTextW(buf, text, -1, &measured, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
		RECT label = {r.left + 4, r.top, r.right, r.bottom};
		DrawTextW(buf, text, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

		// A line after the heading, as the light style draws
		int line_left = label.left + (measured.right - measured.left) + 8;
		int middle = (r.top + r.bottom) / 2;
		if (line_left < r.right)
			fill(buf, {line_left, middle, r.right - 4, middle + 1}, colors.border);
		SelectObject(buf, old_font);
	});
	return CDRF_SKIPDEFAULT;
}

}

window_theme::window_theme() {
	BufferedPaintInit();
}

window_theme::~window_theme() {
	BufferedPaintUnInit();
	if (m_face_brush)
		DeleteObject(m_face_brush);
	if (m_field_brush)
		DeleteObject(m_field_brush);
}

void window_theme::apply(HWND window, bool dark) {
	m_colors = make_palette(dark);
	if (m_face_brush)
		DeleteObject(m_face_brush);
	if (m_field_brush)
		DeleteObject(m_field_brush);
	m_face_brush = CreateSolidBrush(m_colors.face);
	m_field_brush = CreateSolidBrush(m_colors.field);
	set_dark_title_bar(window, dark);

	// Windows' dark visual styles go by these names. A null name puts back the normal style.
	const wchar_t* explorer = dark ? L"DarkMode_Explorer" : nullptr;
	const wchar_t* fields = dark ? L"DarkMode_CFD" : nullptr;
	auto theme_control = [&](HWND control) {
		std::wstring name = class_of(control);
		auto ref = reinterpret_cast<DWORD_PTR>(this);
		if (name == WC_BUTTONW || name == WC_LISTBOXW || name == UPDOWN_CLASSW) {
			SetWindowTheme(control, explorer, nullptr);
			if (name == WC_BUTTONW && is_check_or_radio(control))
				SetWindowSubclass(control, check_proc, subclass_id, ref);
		} else if (name == WC_EDITW || name == WC_COMBOBOXW) {
			SetWindowTheme(control, fields, nullptr);
		} else if (name == WC_LISTVIEWW) {
			SetWindowTheme(control, explorer, nullptr);
			SetWindowTheme(ListView_GetHeader(control), dark ? L"DarkMode_ItemsView" : nullptr, nullptr);
			ListView_SetBkColor(control, m_colors.field);
			ListView_SetTextBkColor(control, m_colors.field);
			ListView_SetTextColor(control, m_colors.text);
			SetWindowSubclass(control, list_proc, subclass_id, ref);
		} else if (name == WC_TABCONTROLW) {
			SetWindowSubclass(control, tab_proc, subclass_id, ref);
		} else if (name == WC_STATICW) {
			LONG type = GetWindowLongW(control, GWL_STYLE) & SS_TYPEMASK;
			if (type == SS_LEFT || type == SS_CENTER || type == SS_RIGHT || type == SS_LEFTNOWORDWRAP)
				SetWindowSubclass(control, static_proc, subclass_id, ref);
		}
	};
	// Controls in a child that holds controls of its own, as WS_EX_CONTROLPARENT marks, too, and the
	// scroll bars of that child
	auto theme_children = [&](auto& self, HWND parent) -> void {
		for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
			theme_control(child);
			if (GetWindowLongW(child, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) {
				SetWindowTheme(child, explorer, nullptr);
				self(self, child);
			}
		}
	};
	theme_children(theme_children, window);

	// Tooltips are popups the window owns rather than its children
	struct owned_tooltips {
		HWND owner;
		const wchar_t* theme;
	} tooltips = {window, explorer};
	EnumThreadWindows(GetCurrentThreadId(), [](HWND popup, LPARAM lp) {
		auto* t = reinterpret_cast<owned_tooltips*>(lp);
		if (GetWindow(popup, GW_OWNER) == t->owner && class_of(popup) == TOOLTIPS_CLASSW)
			SetWindowTheme(popup, t->theme, nullptr);
		return TRUE;
	}, reinterpret_cast<LPARAM>(&tooltips));

	RedrawWindow(window, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
}

bool window_theme::handle(HWND window, UINT msg, WPARAM wp, LPARAM lp, LRESULT& result) {
	if (!m_colors.dark)
		return false;

	auto color = [&](COLORREF background, HBRUSH brush) {
		HDC dc = reinterpret_cast<HDC>(wp);
		SetTextColor(dc, m_colors.text);
		SetBkColor(dc, background);
		result = reinterpret_cast<LRESULT>(brush);
		return true;
	};

	switch (msg) {
	case WM_ERASEBKGND: {
		RECT client;
		GetClientRect(window, &client);
		FillRect(reinterpret_cast<HDC>(wp), &client, m_face_brush);
		result = 1;
		return true;
	}

	case WM_CTLCOLORDLG:
	case WM_CTLCOLORBTN:
		return color(m_colors.face, m_face_brush);

	case WM_CTLCOLORSTATIC:
		// Read-only boxes ask as static text does, and keep the color of boxes
		if (class_of(reinterpret_cast<HWND>(lp)) == WC_EDITW)
			return color(m_colors.field, m_field_brush);
		return color(m_colors.face, m_face_brush);

	case WM_CTLCOLOREDIT:
	case WM_CTLCOLORLISTBOX:
		return color(m_colors.field, m_field_brush);

	case WM_NOTIFY: {
		const auto& header = *reinterpret_cast<const NMHDR*>(lp);
		if (header.code != NM_CUSTOMDRAW)
			return false;
		std::wstring name = class_of(header.hwndFrom);
		if (name == WC_BUTTONW && is_check_or_radio(header.hwndFrom)) {
			result = draw_check_or_radio(reinterpret_cast<const NMCUSTOMDRAW&>(header), m_colors);
			return true;
		}
		if (name == WC_LISTVIEWW) {
			result = draw_list_group(reinterpret_cast<NMLVCUSTOMDRAW&>(const_cast<NMHDR&>(header)), m_colors);
			return true;
		}
		return false;
	}
	}
	return false;
}

}
