#pragma once

// The GDI+ headers. They use min and max, which NOMINMAX keeps out of windows.h.

#include <algorithm>

#include <windows.h>
#include <objidl.h>

namespace Gdiplus {
using std::max;
using std::min;
}

#include <gdiplus.h>

namespace tegu {

// The color as GDI+ takes it, opaque
inline Gdiplus::Color gdiplus_color(COLORREF c) {
	return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
}

}
