"""Render the original arcade feedback cues as mono PCM wave files."""

from math import exp, pi, sin, tanh
from pathlib import Path
import struct
import sys
import wave


RATE = 8000


def bell(t, note, tail):
    if t < 0:
        return 0
    phase = 2 * pi * note * t
    envelope = min(1, t / .007) * exp(-t / tail)
    return envelope * (sin(phase) + .24 * sin(phase * 2.01) + .09 * sin(phase * 3.97))


def trick(t):
    # A short upward sweep leaves room for the different landing cue.
    phase = 2 * pi * (390 * t + 2900 * t * t)
    return .65 * sin(phase) * min(1, t / .012) * exp(-t / .047)


CLIPS = {
    "item": (.15, lambda t: .75 * bell(t, 698.46, .032) + .48 * bell(t - .041, 1046.50, .032)),
    "trick": (.18, trick),
    "land": (.28, lambda t: .50 * bell(t, 174.61, .04) + .83 * bell(t - .018, 523.25, .064)
             + .52 * bell(t - .072, 783.99, .065)),
    "lap": (.30, lambda t: .56 * bell(t, 659.25, .055) + .64 * bell(t - .065, 880, .065)
            + .58 * bell(t - .128, 1046.50, .07)),
}


def main(output):
    output.mkdir(parents=True, exist_ok=True)
    for name, (duration, cue) in CLIPS.items():
        samples = []
        for i in range(round(duration * RATE)):
            t = i / RATE
            fade = min(1., (duration - t) / .019)
            samples.append(round(24200 * tanh(cue(t)) * fade))
        with wave.open(str(output / (name + ".wav")), "wb") as snd:
            snd.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            snd.writeframes(struct.pack(f"<{len(samples)}h", *samples))


if __name__ == "__main__":
    main(Path(sys.argv[1]))
