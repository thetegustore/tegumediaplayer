#include "app/gdi.hpp"

namespace tegu {

void fill(HDC dc, const RECT& r, COLORREF color) {
	SetDCBrushColor(dc, color);
	FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

}
