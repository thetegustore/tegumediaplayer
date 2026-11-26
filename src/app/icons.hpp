#pragma once

#include "app/gdiplus.hpp"

#include <windows.h>

namespace tegu {

// The pictures on the player's buttons
enum class icon {
	play,
	pause,
	previous,
	next,
	enter_fullscreen,
	leave_fullscreen,
	repeat,
	repeat_one,
	shuffle,
	playlist,
	speaker,
	speaker_muted,
	add,
	remove,
	move_up,
	move_down,
};

// Draws the icon in a square of side 1 around the origin, which the graphics' transform places and
// scales. Strokes have round ends.
void draw_icon(Gdiplus::Graphics& g, icon which, COLORREF color);

// Draws the icon with smooth edges in the middle of the rectangle, size pixels across.
void draw_icon(HDC dc, const RECT& rect, int size, icon which, COLORREF color);

}
