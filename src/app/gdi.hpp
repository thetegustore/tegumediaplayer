#pragma once

#include <windows.h>

namespace tegu {

// Paints the rectangle in the color, with the device context's DC brush
void fill(HDC dc, const RECT& r, COLORREF color);

}
