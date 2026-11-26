#include "app/ui_font.hpp"

#include <cwchar>

namespace tegu {

namespace {

NONCLIENTMETRICSW nonclient_metrics(UINT dpi) {
	NONCLIENTMETRICSW metrics = {sizeof(metrics)};
	SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
	return metrics;
}

LOGFONTW message_font(UINT dpi) {
	return nonclient_metrics(dpi).lfMessageFont;
}

}

HFONT create_menu_font(UINT dpi) {
	LOGFONTW font = nonclient_metrics(dpi).lfMenuFont;
	return CreateFontIndirectW(&font);
}

HFONT create_message_font(UINT dpi, int size_percent, LONG weight) {
	LOGFONTW font = message_font(dpi);
	font.lfHeight = MulDiv(font.lfHeight, size_percent, 100);
	if (weight)
		font.lfWeight = weight;
	return CreateFontIndirectW(&font);
}

HFONT create_monospace_font(UINT dpi) {
	LOGFONTW font = message_font(dpi);
	font.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
	wcscpy_s(font.lfFaceName, L"Consolas");
	return CreateFontIndirectW(&font);
}

}
