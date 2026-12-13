#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Crop the generated metal and jade icon sheets into UiIcon order."""
from pathlib import Path

from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[1]
CELL = 24
ICONS = {
    "hud-symbols-source.png": (0, 1, 2, 6, 7, 9, 21, 22, 8, 3, 4, 10),
    "menu-symbols-source.png": (5, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 23),
}


def icons_atlas(cell=CELL):
    atlas = Image.new("RGBA", (6 * cell, 4 * cell))
    for name, indices in ICONS.items():
        image = Image.open(ROOT / "resources/brand" / name).convert("RGBA")
        for i, index in enumerate(indices):
            col, row = i % 4, i // 4
            sprite = image.crop((col * image.width // 4, row * image.height // 3,
                                 (col+1) * image.width // 4, (row+1) * image.height // 3))
            bounds = sprite.getchannel("A").point(lambda alpha: 255 if alpha>=127 else 0).getbbox()
            sprite = sprite.crop(bounds)
            if index in (3, 4):
                alpha = sprite.getchannel('A')
                sprite = ImageOps.colorize(sprite.getchannel('G'), '#83450d', '#fff6ba', '#ffbc42', midpoint=100)
                sprite.putalpha(alpha)
            sprite.thumbnail((cell*7//8, cell*7//8), Image.Resampling.LANCZOS)
            x, y = index % 6 * cell, index // 6 * cell
            atlas.paste(sprite, (x + (cell-sprite.width)//2, y + (cell-sprite.height)//2))
    return atlas


if __name__ == "__main__":
    icons_atlas().save(
        ROOT / "resources/ui/controls-glyphs.png", optimize=True)
