"""Map local Blender UVs into the padded, indexed PXA texture pages."""
from pathlib import Path
cells = {}
# These aliases use the unused right-hand margin of each shop lightmap.
# Each local U interval starts beyond the chart, with a one texel guard.
shop_tiles = ("KERBSTONE", "GULLY", "DOORMAT", "SILL", "JADETOP",
              "CALENDAR", "CHOPSTICKS", "RICEDISH", "TEACUP")

def shop_uv(tile, u, v):
    assert -.0001 <= u <= 1.0001 and -.0001 <= v <= 1.0001, (tile, u, v)
    return (round(((7 + shop_tiles.index(tile)%5)*24 + 1 + 22*u)*16),
            round((1 + 22*v)*16))

for row in Path(__file__).with_name("atlases.txt").read_text().splitlines():
    page, _, size, *names = row.split()
    assert len(names) == 16
    for i, name in enumerate(names):
        assert name not in cells
        cells[name] = (page, i%4, i//4, int(size))

# The enamel is consumed by the sign baker before the four cells are
# reused. Do not let a Blender mesh accidentally bind an obsolete name.
for old, new in zip(("SIGNRED", "SIGNJADE", "SIGNBLUE", "SIGNWOOD"),
                    ("BRICKBAY", "TEABAY", "GRATING", "TAPEUNIT"), strict=True):
    cells[new] = cells.pop(old)


def atlas_uv(tile, u, v):
    page, x, y, side = cells[tile]
    def pad(a):
        assert -.0001 <= a <= 1.0001, (tile, u, v)
        return (1.5 + max(0., min(1., a))*(side-3))/side
    return ((x+pad(u))/4, (y+pad(v))/4)
