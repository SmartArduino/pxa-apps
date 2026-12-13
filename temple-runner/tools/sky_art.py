"""Build four side faces per scene in one indexed atlas, sampled from a periodic horizon."""
import math

# Colors 2..15 are shared with the scene palette. The horizon layers also use
# the paving and vegetation ramps, so no palette switch is needed at runtime.
SKY_COLORS = [0x325d80, 0x5486a3, 0x79a7b8, 0xa3c8cb, 0xc9dbce, 0xece4bf,
              0xffedbd, 0xb77c68, 0xd89871, 0xeab58a, 0x1d304b, 0x364e67,
              0x546c82, 0x778b99]


# Odd indices in the stone, moss and wood ramps hold 24 sky shades per scene.
# Material pixels use the adjacent even shade.
# The sky texture and the scene renderer share these RGB endpoints.
MIST = (0x91aa9a, 0xc5a584, 0x526e7c)
RIVER = (0x497e76, 0x627e74, 0x294952)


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


def sky_face(theme, angle, y):
    sine, cos = math.sin, math.cos
    # All angular functions repeat exactly after a revolution.
    cloud = (sine(angle*7 + y*.11) + .52*sine(angle*17-y*.19)
             + .24*cos(angle*39+y*.28) + .12*sine(angle*81-y*.42))
    haze = y*.39 + cloud*.35
    if 9 < y < 39:
        thickness = max(0., cloud - .48 - .45*cos(y*.34))
        haze += min(7., thickness*5.6)
    # Keep a continuous shade until the four sky samples have been integrated.
    # Integer samples below refer to fixed artwork palette indices.
    color = max(0., min(23., haze))
    sun_x = (.32, -.48, 1.13)[theme]
    dx = math.remainder(angle-sun_x, 2*math.pi)*83
    if theme == 2 and y < 35:
        # Fixed stars use angular cells, so both sides of a cube edge agree.
        cell = round((angle % (2*math.pi)) * 80 / (2*math.pi)) % 80
        star_dx = math.remainder(angle-cell*2*math.pi/80, 2*math.pi)
        if cell % 5 != 1 and abs(star_dx)<.005 and round(y) == 5 + (cell*17 + cell*cell)%27:
            color = 5 if cell % 4 == 0 else 15
    if dx*dx+(y-26)**2 < 19:
        color = (8, 8, 7)[theme]
    # Three scales of peaks, with a lit shoulder on the sun-facing slope.
    for layer in range(3):
        phase = angle + layer*.73 + theme*.39
        crest = (44+layer*7 + 4*sine(phase*3) + 3.4*cos(phase*7)
                 - 3*abs(sine(phase*13)) + 1.4*sine(phase*27))
        if y >= crest:
            base = ((40, 94, 78), (250, 247, 114), (15, 14, 12))[theme][layer]
            color = base + (2 if base>=16 and y-crest<3 and cos(phase*7)>0 else 0)
    # Stepped silhouettes with a lintel and a slit of sky between the piers.
    local = math.remainder(angle+.21+theme*.86, math.pi/2)*82
    dx = abs(local)
    if (51<y<65 and dx<8 and (dx>2 or y<55)) or (48<y<=51 and dx<10) or (45<y<=48 and dx<6) or (42<y<=45 and dx<2):
        color = (98, 244, 13)[theme] if local>0 else (108, 247, 14)[theme]
    return color


def atlas(theme, palette):
    # Four subpixel taps soften the sun and ridge silhouettes. Use angular
    # offsets so both faces at each cube seam share the same samples.
    from functools import lru_cache
    candidates = [i for i in range(2, 256) if palette[i] and not 208 <= i < 224]
    rgb = [((c >> 11)*255//31, ((c >> 5)&63)*255//63, (c&31)*255//31) for c in palette]
    @lru_cache(None)
    def resolve(indices):
        if indices[0] == indices[-1]:
            return indices[0]
        average = tuple(sum(rgb[i][k] for i in indices)/4 for k in range(3))
        return min(candidates, key=lambda i:sum((a-b)**2 for a,b in zip(average,rgb[i])))

    # Ordered thresholds in panorama texels. Shared edge texels use the same
    # phase, including the wrap from west to north. No per-frame noise.
    mask = [[0]]
    for size in (1, 2, 4):
        mask = [[4*mask[y % size][x % size] + ((0, 2), (3, 1))[y//size][x//size]
                 for x in range(2*size)] for y in range(2*size)]

    def quantize(shade, threshold):
        low = int(shade)
        return 17 + theme*48 + 2*(low + (shade-low > threshold))

    @lru_cache(None)
    def haze_index(index, amount):
        target = [(MIST[theme] >> shift) & 255 for shift in (16, 8, 0)]
        mixed = [v+(w-v)*amount/24 for v,w in zip(rgb[index], target)]
        return min(candidates, key=lambda i: sum((a-b)**2 for a,b in zip(mixed,rgb[i])))

    pixels = bytearray(256*144)
    for face in range(4):
        for x in range(128):
            angle = face*math.pi/2 + math.atan(2*x/127-1)
            panorama_x = (face*127+x) % 508
            if x == 127:
                angle = ((face+1) % 4)*math.pi/2 - math.pi/4
            for y in range(72):
                threshold = (mask[y % 8][panorama_x % 8]+.5)/64
                taps = [sky_face(theme, angle+da, y+dy)
                        for da in (-.003, .003) for dy in (-.25, .25)]
                if all(isinstance(t, float) for t in taps):
                    index = quantize(sum(taps)/4, threshold)
                else:
                    index = resolve(tuple(sorted(quantize(t, threshold) if isinstance(t, float)
                                                 else t for t in taps)))
                # Mist collects in the valley. Angular ripples and the dither
                # phase join at cube seams and remain still as the camera turns.
                if y >= 37:
                    drift = 1.6*math.sin(angle*3)+.8*math.sin(angle*9+.4)
                    amount = min(1., max(0., (y-37+drift)/27))
                    index = haze_index(index, min(24, int(24*amount+threshold)))
                if y >= 64:
                    water = min(7., max(0., (y-64)/7*7 + .35*math.sin(angle*5)*(71-y)/7))
                    index = 161+16*theme+2*int(water+threshold)
                pixels[(face//2*72+y)*256+face%2*128+x] = index
    return pixels
