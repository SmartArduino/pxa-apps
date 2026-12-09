"""Verify adjacent opaque pages cover every row in real simulator screenshots."""
from simulator import *


def check_join(device, name):
    def capture():
        device.shot(name)
        with Image.open(device.state / (name + '.png')) as frame:
            column = frame.convert('RGB').crop((160, 0, 161, device.h))
            return any(column.getpixel((0, y)) == (0, 255, 255) for y in range(column.height))
    wait_for(capture)
    screenshot = Image.open(device.state / (name + '.png')).convert('RGB')
    for x in [device.w // 3, 2 * device.w // 3]:
        # The first two solid panels are yellow and cyan. Toolbars are outside
        # the interval delimited by the last yellow row and the first cyan row.
        rows = [screenshot.getpixel((x, y)) for y in range(device.h)]
        last = max(y for y, (r, g, b) in enumerate(rows) if min(r, g) > 245 and b < 10)
        first = next(y for y, (r, g, b) in enumerate(rows) if y > last and min(g, b) > 245 and r < 10)
        print(name, x, 'last yellow', last, 'first cyan', first, flush=True)
        assert first == last + 1, (name, x, rows[last:first + 1])


server = subprocess.Popen([sys.executable, str(Path(__file__).with_name('fixture.py')),
                           '--port', '18929', '--pages', '4', '--width', '800',
                           '--height', '1132', '--solid-panels'],
                          stdout=(out / 'fixture.log').open('w'), stderr=subprocess.STDOUT)
try:
    os.environ['PXA_RESOURCE_EXTERNAL_BYTES'] = str(8 * 1024 * 1024)
    time.sleep(.3)
    for dpi in (160, 305):
        with Sim(f'dpi-{dpi}', 480, 854, dpi) as device:
            enter(device, True)
            wait_for(lambda: 'MANGA prefetched=1 ' in text(device))
            check_join(device, 'rest')
            end = hold(device, -163)
            check_join(device, 'drag')
            release(device, end)
            check_join(device, 'release')
            for phase, x, finger in [('DOWN', 160, 0), ('DOWN', 320, 1),
                                     ('MOVE', 104, 0), ('MOVE', 376, 1),
                                     ('UP', 104, 0), ('UP', 376, 1)]:
                device.pointer(phase, x, 510, finger)
            wait_for(lambda: 'MANGA pinch_permille=' in text(device))
            check_join(device, 'zoom')
            swipe(device, 94)
            check_join(device, 'reverse')
finally:
    server.terminate()
    server.wait(timeout=5)

# Several boundaries on one screen also exercise nonzero panel origins at a
# fractional display density. The three colors are exactly representable in RGB565.
server = subprocess.Popen([sys.executable, str(Path(__file__).with_name('fixture.py')),
                           '--port', '18929', '--pages', '16', '--width', '800',
                           '--first-height', '397', '--height', '206', '--solid-panels'],
                          stdout=(out / 'short-fixture.log').open('w'), stderr=subprocess.STDOUT)
try:
    time.sleep(.3)
    with Sim('short', 480, 854, 200) as device:
        enter(device, True)
        wait_for(lambda: 'MANGA prefetched=6 ' in text(device))
        palette = {(255, 255, 0), (0, 255, 255), (255, 0, 255)}
        for offset in range(6):
            if offset:
                swipe(device, -11)
            device.shot(f'short-{offset}')
            screenshot = Image.open(device.state / f'short-{offset}.png').convert('RGB')
            rows = [screenshot.getpixel((240, y)) for y in range(90, 764)]
            assert set(rows) == palette, (offset, [y + 90 for y, pixel in enumerate(rows) if pixel not in palette])
        print('Multiple short pages at six scroll positions passed.', flush=True)
finally:
    server.terminate()
    server.wait(timeout=5)
