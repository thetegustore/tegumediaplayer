#include "app/icon_pixels.hpp"

namespace tegu {

pixel_image icon_pixels(HICON icon) {
	ICONINFO info = {};
	if (!icon || !GetIconInfo(icon, &info))
		return {};

	pixel_image image;
	BITMAP bitmap = {};
	if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap) && bitmap.bmWidth == bitmap.bmHeight) {
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = bitmap.bmWidth;
		bi.bmiHeader.biHeight = -bitmap.bmHeight;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		image.pixels.resize(size_t(bitmap.bmWidth) * size_t(bitmap.bmHeight));
		HDC dc = GetDC(nullptr);
		if (GetDIBits(dc, info.hbmColor, 0, UINT(bitmap.bmHeight), image.pixels.data(), &bi, DIB_RGB_COLORS) == bitmap.bmHeight)
			image.width = image.height = bitmap.bmWidth;
		else
			image.pixels.clear();
		ReleaseDC(nullptr, dc);
	}

	if (info.hbmColor)
		DeleteObject(info.hbmColor);
	if (info.hbmMask)
		DeleteObject(info.hbmMask);
	return image;
}

}
