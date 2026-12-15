#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise controller input and hint visibility through the product simulator."""
import argparse
from contextlib import ExitStack
from io import BytesIO
from pathlib import Path
import re
import tempfile
import time

from PIL import Image

from verify_lan import Player


def key(player, name, hold=.14):
    # The desktop host maps these keys to its controller input events.
    player.command(f"KEY_DOWN {name}")
    time.sleep(hold)
    player.command(f"KEY_UP {name}")
    time.sleep(.22)


def capture(player, path):
    png = player.command("SCREENSHOT")
    path.write_bytes(png)
    return Image.open(BytesIO(png)).convert("RGB")


def home_badge_region(player, image):
    width = min(720, max(480, player.w*5//8))
    right = (player.w-width)//2+24+width*246//480
    top = max(214, player.h-128)
    return image.crop(tuple(round(value*ratio) for value, ratio in zip(
        (right-38, top+8, right-5, top+31),
        (player.width/player.w, player.height/player.h)*2,
    ))).tobytes()


STATE = r"Iron Dawn state chapter=0 screen=(\d+) time=\d+ credits=(\d+)"


def check(player, output, compact):
    player.ready()
    touch_home = capture(player, output/"home-touch.png")
    time.sleep(.4)
    neutral_home = capture(player, output/"home-idle.png")
    assert home_badge_region(player, touch_home) == home_badge_region(player, neutral_home)
    key(player, "Q")  # L has no menu shortcut but is genuine controller input.
    pad_home = capture(player, output/"home-controller.png")
    assert home_badge_region(player, pad_home) != home_badge_region(player, touch_home)
    key(player, "UP")
    moved_focus = capture(player, output/"home-focus-moved.png")
    assert home_badge_region(player, moved_focus) == home_badge_region(player, touch_home)
    key(player, "DOWN")
    player.tap(player.w/2, 70)
    time.sleep(.35)
    restored = capture(player, output/"home-touch-restored.png")
    assert home_badge_region(player, restored) == home_badge_region(player, touch_home)

    key(player, "Z", .6)  # A enters the briefing once, even when held.
    player.wait("Iron Dawn saved")
    assert not re.search(r"Iron Dawn state chapter=0 screen=3", player.log.read_text())
    for _ in range(8):
        key(player, "Z")
        if re.search(r"Iron Dawn state chapter=0 screen=3", player.log.read_text()):
            break
    initial = player.wait(r"Iron Dawn state chapter=0 screen=3 time=\d+ credits=(\d+)")
    battle = capture(player, output/"battle-controller.png")
    player.tap(player.w/4, 20)
    time.sleep(.25)
    touch_battle = capture(player, output/"battle-touch.png")
    hud = (0, player.height*18//20, player.width//2, player.height-5)
    assert battle.crop(hud).tobytes() != touch_battle.crop(hud).tobytes()
    key(player, "RIGHT", .52)
    panned = capture(player, output/"battle-panned.png")
    box = (player.width//5, player.height//3, player.width//2, player.height//2)
    assert panned.crop(box).tobytes() != battle.crop(box).tobytes()
    key(player, "Q")  # L returns to HQ; A selects the entity under the cursor.
    key(player, "Z")

    if compact:
        marker = len(player.log.read_text())
        key(player, "Z")  # HQ selection opens the construction drawer at the first card.
        built = player.wait(STATE, start=marker)
        assert built[1] == "3" and int(built[2]) < int(initial[1]), built.groups()
        capture(player, output/"construction-controller.png")
        key(player, "X")  # B closes the drawer and restores battlefield input.
        key(player, "W")  # R moves focus to the battle buttons.
        for _ in range(3):
            key(player, "RIGHT")
        key(player, "Z")  # Open tactics with controller navigation.
        key(player, "Z")  # Enable box selection.
        key(player, "Z")  # Place the first corner.
        key(player, "RIGHT", .8)
        key(player, "UP", .15)
        marker = len(player.log.read_text())
        key(player, "Z")
        player.wait(r"Iron Dawn selection ids=\d+,", start=marker)
    marker = len(player.log.read_text())
    key(player, "ENTER")
    player.wait(r"Iron Dawn state chapter=0 screen=4", start=marker)
    capture(player, output/"pause-controller.png")
    key(player, "ENTER")
    key(player, "S")  # Y selects the whole army.
    marker = len(player.log.read_text())
    key(player, "A")  # X stops the selected units.
    state = player.wait(STATE+r".*selected=(\d+)", start=marker)
    assert state[1] == "3" and int(state[3]) > 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("simulator", "package", "publisher-key", "output"):
        parser.add_argument("--"+name, type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    with tempfile.TemporaryDirectory(prefix="iron-pad-") as tmp:
        for width, height in ((320, 240), (800, 480)):
            with ExitStack() as stack:
                name = f"{width}x{height}"
                output = args.output/name
                player = Player(args, output, Path(tmp)/f"{name}.sock", width, height)
                stack.callback(player.close)
                check(player, output, compact=width < 400)
                print(f"PASS {name}: hints, touch switching, menus, battlefield and pause", flush=True)


if __name__ == "__main__":
    main()
