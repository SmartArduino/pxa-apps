"""Shared RGB endpoints and fallback colours for the scene palette."""

SKY_COLORS = [0x325d80, 0x5486a3, 0x79a7b8, 0xa3c8cb, 0xc9dbce, 0xece4bf,
              0xffedbd, 0xb77c68, 0xd89871, 0xeab58a, 0x1d304b, 0x364e67,
              0x546c82, 0x778b99]


# Odd indices in the stone, moss and wood ramps hold 24 sky shades per scene.
# Material pixels use the adjacent even shade.
# The sky texture and the scene renderer share these RGB endpoints.
MIST = (0x92c9b0, 0xeab288, 0x497e9c)
RIVER = (0x316f6a, 0x75595a, 0x193e56)


def water_colors():
    for theme in range(3):
        for step in range(8):
            color = 0
            for shift in (16, 8, 0):
                a, b = MIST[theme] >> shift & 255, RIVER[theme] >> shift & 255
                color |= round(a + (b-a)*step/7) << shift
            yield 161 + 16*theme + 2*step, color


def gradient_colors():
    stops = ((0x39698b, 0x90bac7, 0xf4e8bd),
             (0x795c79, 0xe3a183, 0xffe7aa),
             (0x162b48, 0x385773, 0x97a9af))
    for theme, anchors in enumerate(stops):
        for shade in range(24):
            t = shade / 23 * 2
            segment = min(1, int(t))
            mix = t - segment
            color = 0
            for shift in (16, 8, 0):
                a = anchors[segment] >> shift & 255
                b = anchors[segment+1] >> shift & 255
                color |= round(a + (b-a)*mix) << shift
            yield 17 + theme*48 + shade*2, color
