"""Packs the icon drawings into client/icon.ico, the icon of ttt_client.exe.

    python tools/make_icon.py

Each size is its own drawing, assets/ui/icon_<size>.png: edit those and run
this again. The big 256 px icon is the 48 px one with every pixel 6 wide.

Needs Pillow.
"""
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SIZES = (16, 24, 32, 48)
BIG, SCALE = 256, 6

small = [Image.open(ROOT / f"assets/ui/icon_{n}.png").convert("RGBA") for n in SIZES]
pixels = small[-1].resize((SIZES[-1] * SCALE,) * 2, Image.NEAREST)
big = pixels.crop(((pixels.width - BIG) // 2,) * 2 + ((pixels.width + BIG) // 2,) * 2)
big.save(ROOT / "client/icon.ico", sizes=[(n, n) for n in SIZES + (BIG,)], append_images=small)
print("client/icon.ico")
