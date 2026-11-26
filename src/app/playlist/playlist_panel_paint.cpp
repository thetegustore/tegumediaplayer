// Drawing the playlist panel: its background and left edge, the item that plays in bold, the line
// where dragged items would go, and the icons of its buttons

#include "app/playlist/playlist_panel.hpp"

#include "app/gdi.hpp"
#include "app/icons.hpp"
#include "app/window_proc.hpp"

#include <commctrl.h>

#include <algorithm>

namespace tegu {

namespace {

// Sizes in pixels at 96 DPI
constexpr int icon_size = 14;
constexpr int drop_line_height = 2;

}

void playlist_panel::paint(HDC dc) {
	const palette& colors = m_theme.colors();
	RECT client;
	GetClientRect(m_hwnd, &client);
	fill(dc, client, colors.face);
	// A line along the edge that drags the width, between the panel and the video
	fill(dc, {0, 0, 1, client.bottom}, colors.border);
}

LRESULT playlist_panel::draw_list(NMLVCUSTOMDRAW& draw) {
	switch (draw.nmcd.dwDrawStage) {
	case CDDS_PREPAINT:
		return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;

	case CDDS_ITEMPREPAINT:
		if (draw.nmcd.dwItemSpec == m_items->current()) {
			SelectObject(draw.nmcd.hdc, m_bold_font);
			return CDRF_NEWFONT;
		}
		return CDRF_DODEFAULT;

	case CDDS_POSTPAINT: {
		if (!m_dragging || !m_drop_index || m_items->empty())
			return CDRF_DODEFAULT;
		// Above the item at the index, or below the last item for the end
		size_t count = m_items->size();
		RECT item = {};
		ListView_GetItemRect(m_list, int(std::min(*m_drop_index, count - 1)), &item, LVIR_BOUNDS);
		int y = *m_drop_index < count ? item.top : item.bottom;
		int h = dpi_scale(m_list, drop_line_height);
		RECT client;
		GetClientRect(m_list, &client);
		fill(draw.nmcd.hdc, {client.left, y - h / 2, client.right, y - h / 2 + h}, m_theme.colors().highlight);
		return CDRF_DODEFAULT;
	}

	default:
		return CDRF_DODEFAULT;
	}
}

LRESULT playlist_panel::draw_button(NMCUSTOMDRAW& draw) {
	if (draw.dwDrawStage == CDDS_PREPAINT)
		return CDRF_NOTIFYPOSTPAINT;
	if (draw.dwDrawStage != CDDS_POSTPAINT)
		return CDRF_DODEFAULT;

	icon which = icon::add;
	switch (GetDlgCtrlID(draw.hdr.hwndFrom)) {
	case remove_id:
		which = icon::remove;
		break;
	case move_up_id:
		which = icon::move_up;
		break;
	case move_down_id:
		which = icon::move_down;
		break;
	default:
		break;
	}
	const palette& colors = m_theme.colors();
	COLORREF color = IsWindowEnabled(draw.hdr.hwndFrom) ? colors.text : colors.gray_text;
	draw_icon(draw.hdc, draw.rc, dpi_scale(m_hwnd, icon_size), which, color);
	return CDRF_DODEFAULT;
}

}
