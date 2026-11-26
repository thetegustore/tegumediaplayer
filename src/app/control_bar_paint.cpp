// Drawing the control bar in the palette's colors, with themed buttons and sliders. GDI+ draws the
// volume meter with smooth edges.

#include "app/control_bar.hpp"

#include "app/gdi.hpp"
#include "app/gdiplus.hpp"
#include "app/icons.hpp"
#include "app/volume_steps.hpp"
#include "app/window_proc.hpp"
#include "ui_strings.hpp"
#include "util/time_text.hpp"

#include <vssym32.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace tegu {

namespace {

// Sizes in pixels at 96 DPI
constexpr int icon_size = 16;
constexpr int channel_height = 6;

// The volume meter and the speed slider fill again each time past their range, each time in the
// next color over the full fill below. The first layer has the highlight color, and after it the
// boost colors repeat.
const COLORREF boost_colors[] = {RGB(240, 180, 30), RGB(240, 120, 30), RGB(220, 50, 50), RGB(180, 70, 210)};

COLORREF blend(COLORREF a, COLORREF b, int a_percent) {
	auto mix = [&](int x, int y) { return (x * a_percent + y * (100 - a_percent)) / 100; };
	return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
}

COLORREF meter_layer_color(int layer, bool muted, const palette& colors) {
	if (layer == 0)
		return muted ? colors.gray_text : colors.highlight;
	COLORREF c = boost_colors[size_t(layer - 1) % std::size(boost_colors)];
	return muted ? blend(c, colors.face, 40) : c;
}

}

void control_bar::paint(HDC dc, const RECT& client) {
	fill(dc, client, m_colors.face);

	// The times beside the seek bar. The time left rounds up, so it adds up to the length with the
	// elapsed time, which rounds down.
	double shown_time = m_drag == drag::seek ? m_drag_time : m_state.position;
	bool hours = !std::isnan(m_state.duration) && m_state.duration >= 3600;
	SelectObject(dc, m_font);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, m_state.has_media ? m_colors.text : m_colors.gray_text);
	std::wstring elapsed = m_state.has_media ? format_time(shown_time, hours) : L"--:--";
	std::wstring total = L"--:--";
	if (m_state.has_media && m_state.remaining_time && !std::isnan(m_state.duration))
		total = L"-" + format_time(std::ceil(m_state.duration - shown_time), hours);
	else if (m_state.has_media)
		total = format_time(m_state.duration, hours);
	RECT r = m_elapsed_rect;
	DrawTextW(dc, elapsed.c_str(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	r = m_duration_rect;
	DrawTextW(dc, total.c_str(), -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

	paint_seek_bar(dc, shown_time);
	for (int button = 0; button < int(std::size(m_buttons)); button++)
		paint_button(dc, button);
	// The speed slider with a notch under it at each step, which the thumb covers
	int notch_top = (m_speed_rect.top + m_speed_rect.bottom) / 2 + dpi_scale(m_hwnd, channel_height) / 2 + dpi_scale(m_hwnd, 2);
	int notch_count = int(std::lround(speed_range / speed_notch));
	for (int i = 0; i <= notch_count; i++) {
		int x = m_speed_rect.left + int(std::lround(double(i) / notch_count * (m_speed_rect.right - m_speed_rect.left - 1)));
		fill(dc, {x, notch_top, x + 1, notch_top + dpi_scale(m_hwnd, 3)}, m_colors.gray_text);
	}
	int speed_x = 0;
	int lap = speed_lap(m_state.speed, speed_x);
	paint_slider(dc, m_speed_rect, speed_x, lap, m_drag == drag::speed);
	SetTextColor(dc, m_colors.text);
	r = m_speed_unit_rect;
	DrawTextW(dc, ui_string(str::control_bar::speed_unit).data(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	paint_volume(dc);
}

void control_bar::paint_seek_bar(HDC dc, double shown_time) {
	if (!m_state.has_media || std::isnan(m_state.duration) || m_state.duration <= 0) {
		paint_slider(dc, m_seek_rect, -1, 0, false);
		return;
	}
	double fraction = std::clamp(shown_time / m_state.duration, 0.0, 1.0);
	int x = m_seek_rect.left + int(std::lround(fraction * (m_seek_rect.right - m_seek_rect.left)));
	paint_slider(dc, m_seek_rect, x, 0, m_drag == drag::seek);
}

// A channel across the rect, and the thumb at thumb_x unless it is negative. The channel fills up to
// the thumb in the color of the lap, over the full color of the lap before, as the volume meter does.
void control_bar::paint_slider(HDC dc, const RECT& rect, int thumb_x, int lap, bool pressed) {
	int cy = (rect.top + rect.bottom) / 2;
	int h = dpi_scale(m_hwnd, channel_height);
	RECT channel = {rect.left, cy - h / 2, rect.right, cy - h / 2 + h};

	// The trackbar style has no dark version, so the dark mode draws the channel and thumb itself
	HTHEME trackbar = m_colors.dark ? nullptr : m_trackbar_theme;
	if (trackbar) {
		DrawThemeBackground(trackbar, dc, TKP_TRACK, TRS_NORMAL, &channel, nullptr);
	} else if (m_colors.dark) {
		fill(dc, channel, m_colors.border);
		fill(dc, {channel.left + 1, channel.top + 1, channel.right - 1, channel.bottom - 1}, m_colors.field);
	} else {
		DrawEdge(dc, &channel, EDGE_SUNKEN, BF_RECT);
	}

	if (thumb_x < 0)
		return;
	int x = thumb_x;
	RECT inner = {channel.left + 1, channel.top + 1, channel.right - 1, channel.bottom - 1};
	if (lap > 0)
		fill(dc, inner, meter_layer_color(lap - 1, false, m_colors));
	RECT played = {inner.left, inner.top, x, inner.bottom};
	if (played.right > played.left)
		fill(dc, played, meter_layer_color(lap, false, m_colors));

	// The thumb at the position, in the trackbar's own size
	SIZE thumb = {dpi_scale(m_hwnd, 8), dpi_scale(m_hwnd, 18)};
	int state = pressed ? TUS_PRESSED : TUS_NORMAL;
	if (trackbar)
		GetThemePartSize(trackbar, dc, TKP_THUMB, state, nullptr, TS_TRUE, &thumb);
	thumb.cy = std::min(thumb.cy, LONG(rect.bottom - rect.top));
	RECT t = {x - thumb.cx / 2, cy - thumb.cy / 2, x - thumb.cx / 2 + thumb.cx, cy - thumb.cy / 2 + thumb.cy};
	if (trackbar) {
		DrawThemeBackground(trackbar, dc, TKP_THUMB, state, &t, nullptr);
	} else if (m_colors.dark) {
		Gdiplus::Graphics g(dc);
		g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		Gdiplus::GraphicsPath pill;
		float w = float(t.right - t.left);
		pill.AddArc(float(t.left), float(t.top), w, w, 180.0f, 180.0f);
		pill.AddArc(float(t.left), float(t.bottom) - w, w, w, 0.0f, 180.0f);
		pill.CloseFigure();
		Gdiplus::SolidBrush brush(gdiplus_color(pressed ? m_colors.text : m_colors.highlight));
		g.FillPath(&brush, &pill);
	} else {
		DrawFrameControl(dc, &t, DFC_BUTTON, DFCS_BUTTONPUSH | (pressed ? DFCS_PUSHED : 0));
	}
}

void control_bar::paint_button(HDC dc, int button) {
	RECT r = m_buttons[button];
	bool enabled = button_enabled(part(button));
	bool pushed = m_pressed == button && m_hot == button;
	bool on = (part(button) == part::repeat && m_state.repeat != repeat_mode::off) || (part(button) == part::shuffle && m_state.shuffle) ||
		(part(button) == part::playlist && m_state.playlist_shown) || (part(button) == part::mute && m_state.muted);

	int state = !enabled ? PBS_DISABLED : pushed || on ? PBS_PRESSED : m_hot == button ? PBS_HOT : PBS_NORMAL;
	if (m_button_theme)
		DrawThemeBackground(m_button_theme, dc, BP_PUSHBUTTON, state, &r, nullptr);
	else
		DrawFrameControl(dc, &r, DFC_BUTTON, DFCS_BUTTONPUSH | (pushed || on ? DFCS_PUSHED : 0) | (enabled ? 0 : DFCS_INACTIVE));

	icon which = icon::play;
	switch (part(button)) {
	case part::play:
		which = m_state.paused ? icon::play : icon::pause;
		break;
	case part::previous:
		which = icon::previous;
		break;
	case part::next:
		which = icon::next;
		break;
	case part::fullscreen:
		which = m_state.fullscreen ? icon::leave_fullscreen : icon::enter_fullscreen;
		break;
	case part::repeat:
		which = m_state.repeat == repeat_mode::file ? icon::repeat_one : icon::repeat;
		break;
	case part::shuffle:
		which = icon::shuffle;
		break;
	case part::playlist:
		which = icon::playlist;
		break;
	default:
		which = m_state.muted ? icon::speaker_muted : icon::speaker;
		break;
	}
	draw_icon(dc, r, dpi_scale(m_hwnd, icon_size), which, enabled ? m_colors.text : m_colors.gray_text);
}

// A wedge that grows to the right, with the top layer partly filled over the full one below, and
// the volume in percent in the empty corner above its thin end
void control_bar::paint_volume(HDC dc) {
	using namespace Gdiplus;
	const RECT& v = m_volume_rect;
	float left = float(v.left);
	float right = float(v.right) - 1;
	float bottom = float(v.bottom) - 1;
	float top = float(v.top) + 1;
	// The wedge from its thin end to x
	auto add_wedge = [&](GraphicsPath& path, float x) {
		float y = bottom - (bottom - top) * (x - left) / std::max(1.0f, right - left);
		PointF points[] = {{left, bottom}, {x, bottom}, {x, y}};
		path.AddPolygon(points, 3);
	};

	Graphics g(dc);
	g.SetSmoothingMode(SmoothingModeAntiAlias);
	GraphicsPath whole;
	add_wedge(whole, right);
	SolidBrush empty(gdiplus_color(m_colors.field));
	g.FillPath(&empty, &whole);

	int layers = std::max(0, int(std::ceil(m_state.volume)));
	if (layers > 1) {
		SolidBrush below(gdiplus_color(meter_layer_color(layers - 2, m_state.muted, m_colors)));
		g.FillPath(&below, &whole);
	}
	if (layers > 0) {
		GraphicsPath filled;
		add_wedge(filled, left + (m_state.volume - float(layers - 1)) * (right - left));
		SolidBrush top_layer(gdiplus_color(meter_layer_color(layers - 1, m_state.muted, m_colors)));
		g.FillPath(&top_layer, &filled);
	}
	Pen outline(gdiplus_color(m_colors.border), 1.0f);
	g.DrawPath(&outline, &whole);

	std::wstring percent = format_ui_string(str::control_bar::volume_percent, volume_percent(m_state.volume));
	SelectObject(dc, m_small_font);
	SetTextColor(dc, m_state.muted ? m_colors.gray_text : m_colors.text);
	RECT text = v;
	DrawTextW(dc, percent.c_str(), -1, &text, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
}

}
