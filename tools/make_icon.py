"""Builds the application icon (res/app.ico) from a square PNG with Pillow.

usage: py tools/make_icon.py <source.png> <out.ico>
"""

import sys

from PIL import Image

SIZES = [(16, 16), (20, 20), (24, 24), (32, 32), (40, 40), (48, 48), (64, 64), (96, 96), (128, 128), (256, 256)]


def main() -> int:
	if len(sys.argv) != 3:
		print(__doc__, file=sys.stderr)
		return 2
	image = Image.open(sys.argv[1]).convert("RGBA")
	print(f"source {image.size[0]}x{image.size[1]}, corner alpha {image.getpixel((0, 0))[3]}")
	image.save(sys.argv[2], format="ICO", sizes=SIZES)
	return 0


if __name__ == "__main__":
	sys.exit(main())
