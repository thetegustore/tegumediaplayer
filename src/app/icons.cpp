#include "app/icons.hpp"

#include <iterator>

namespace tegu {

void draw_icon(Gdiplus::Graphics& g, icon which, COLORREF color) {
	using namespace Gdiplus;
	SolidBrush brush(gdiplus_color(color));
	Pen pen(gdiplus_color(color), 0.11f);
	pen.SetStartCap(LineCapRound);
	pen.SetEndCap(LineCapRound);
	pen.SetLineJoin(LineJoinRound);

	// A filled triangle with rounded corners
	auto triangle = [&](PointF a, PointF b, PointF c) {
		PointF points[] = {a, b, c};
		GraphicsPath path;
		path.AddPolygon(points, 3);
		g.FillPath(&brush, &path);
		Pen edge(gdiplus_color(color), 0.06f);
		edge.SetLineJoin(LineJoinRound);
		g.DrawPath(&edge, &path);
	};

	switch (which) {
	case icon::play:
		// Shifted right so the triangle's weight sits in the middle
		triangle({-0.30f, -0.42f}, {0.45f, 0.0f}, {-0.30f, 0.42f});
		break;
	case icon::pause:
		for (float x : {-0.32f, 0.10f})
			g.FillRectangle(&brush, x, -0.40f, 0.22f, 0.80f);
		break;
	case icon::previous:
	case icon::next: {
		// A bar on the side the triangle points to
		float side = which == icon::next ? 1.0f : -1.0f;
		triangle({-0.34f * side, -0.36f}, {0.24f * side, 0.0f}, {-0.34f * side, 0.36f});
		float bar_left = which == icon::next ? 0.26f : -0.40f;
		g.FillRectangle(&brush, bar_left, -0.38f, 0.14f, 0.76f);
		break;
	}
	case icon::enter_fullscreen:
	case icon::leave_fullscreen: {
		// A corner in each quadrant, pointing out to enter and in to leave
		bool enter = which == icon::enter_fullscreen;
		float tip = enter ? 0.42f : 0.18f;
		float arm = enter ? 0.28f : 0.24f;
		for (float sx : {-1.0f, 1.0f}) {
			for (float sy : {-1.0f, 1.0f}) {
				float d = enter ? -arm : arm;
				PointF corner[] = {{sx * (tip + d), sy * tip}, {sx * tip, sy * tip}, {sx * tip, sy * (tip + d)}};
				g.DrawLines(&pen, corner, 3);
			}
		}
		break;
	}
	case icon::repeat:
	case icon::repeat_one: {
		// Half of a rounded loop with an arrowhead, then the same half turned around
		for (int turn = 0; turn < 2; turn++) {
			GraphicsState saved = g.Save();
			g.RotateTransform(180.0f * float(turn));
			GraphicsPath path;
			path.AddLine(-0.42f, 0.10f, -0.42f, -0.08f);
			path.AddArc(-0.42f, -0.26f, 0.36f, 0.36f, 180.0f, 90.0f);
			path.AddLine(-0.24f, -0.26f, 0.14f, -0.26f);
			g.DrawPath(&pen, &path);
			PointF head[] = {{0.40f, -0.26f}, {0.14f, -0.44f}, {0.14f, -0.08f}};
			g.FillPolygon(&brush, head, 3);
			g.Restore(saved);
		}
		// A one inside the loop
		if (which == icon::repeat_one) {
			Pen thin(gdiplus_color(color), 0.08f);
			thin.SetStartCap(LineCapRound);
			thin.SetEndCap(LineCapRound);
			thin.SetLineJoin(LineJoinRound);
			PointF one[] = {{-0.07f, -0.06f}, {0.02f, -0.13f}, {0.02f, 0.13f}};
			g.DrawLines(&thin, one, 3);
		}
		break;
	}
	case icon::shuffle: {
		// Two paths that cross, each ending in an arrowhead on the right
		for (float sy : {-1.0f, 1.0f}) {
			GraphicsPath path;
			path.AddBezier(-0.44f, -0.26f * sy, -0.06f, -0.26f * sy, -0.02f, 0.26f * sy, 0.24f, 0.26f * sy);
			g.DrawPath(&pen, &path);
			PointF head[] = {{0.46f, 0.26f * sy}, {0.22f, 0.08f * sy}, {0.22f, 0.44f * sy}};
			g.FillPolygon(&brush, head, 3);
		}
		break;
	}
	case icon::playlist: {
		// Lines of a list, the last two short beside a play triangle
		g.DrawLine(&pen, -0.42f, -0.36f, 0.42f, -0.36f);
		g.DrawLine(&pen, -0.42f, -0.12f, 0.42f, -0.12f);
		g.DrawLine(&pen, -0.42f, 0.12f, 0.0f, 0.12f);
		g.DrawLine(&pen, -0.42f, 0.36f, 0.0f, 0.36f);
		PointF triangle_points[] = {{0.14f, 0.06f}, {0.46f, 0.25f}, {0.14f, 0.44f}};
		g.FillPolygon(&brush, triangle_points, 3);
		break;
	}
	case icon::speaker:
	case icon::speaker_muted: {
		PointF body[] = {{-0.46f, -0.15f}, {-0.24f, -0.15f}, {0.02f, -0.40f}, {0.02f, 0.40f}, {-0.24f, 0.15f}, {-0.46f, 0.15f}};
		g.FillPolygon(&brush, body, int(std::size(body)));
		if (which == icon::speaker_muted) {
			g.DrawLine(&pen, 0.18f, -0.16f, 0.46f, 0.16f);
			g.DrawLine(&pen, 0.18f, 0.16f, 0.46f, -0.16f);
		} else {
			g.DrawArc(&pen, -0.18f, -0.20f, 0.40f, 0.40f, -50.0f, 100.0f);
			g.DrawArc(&pen, -0.34f, -0.36f, 0.72f, 0.72f, -50.0f, 100.0f);
		}
		break;
	}
	case icon::add:
		g.DrawLine(&pen, -0.34f, 0.0f, 0.34f, 0.0f);
		g.DrawLine(&pen, 0.0f, -0.34f, 0.0f, 0.34f);
		break;
	case icon::remove:
		g.DrawLine(&pen, -0.34f, 0.0f, 0.34f, 0.0f);
		break;
	case icon::move_up:
	case icon::move_down: {
		float sy = which == icon::move_down ? 1.0f : -1.0f;
		g.DrawLine(&pen, 0.0f, -0.36f * sy, 0.0f, 0.36f * sy);
		PointF head[] = {{-0.28f, 0.08f * sy}, {0.0f, 0.36f * sy}, {0.28f, 0.08f * sy}};
		g.DrawLines(&pen, head, 3);
		break;
	}
	}
}

void draw_icon(HDC dc, const RECT& rect, int size, icon which, COLORREF color) {
	Gdiplus::Graphics g(dc);
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
	g.TranslateTransform(float(rect.left + rect.right) / 2, float(rect.top + rect.bottom) / 2);
	g.ScaleTransform(float(size), float(size));
	draw_icon(g, which, color);
}

}
