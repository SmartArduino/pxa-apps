"""Verify every packaged voice frame, its cue order and the subtitle timeline."""
import argparse
import ctypes as C
import ctypes.util
import json
import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from bake_cmn import FIRST, NIGHT, YUE, AUDIO, ART, read_script


def decode(target):
    lib = C.CDLL(ctypes.util.find_library('opus'))
    lib.opus_decoder_create.restype = C.c_void_p
    bank = (target / 'assets/voices.bin').read_bytes()
    header = (target / 'generated/voice_bank.inc').read_text()
    rate = int(re.search(r'rate=(\d+);', header)[1])
    assert rate in (16000, 24000)
    offsets = list(map(int, re.search(r'offsets\[\]=\{([^}]+)', header)[1].split(',')))
    names = YUE + FIRST + NIGHT
    assert len(offsets) == len(names) + 1 and offsets[0] == 0 and offsets[-1] == len(bank)
    assert max(np.diff(offsets)) == int(re.search(r'longest=(\d+);', header)[1]) <= 32768
    err = C.c_int()
    decoder = C.c_void_p(lib.opus_decoder_create(rate, 1, C.byref(err)))
    assert decoder and not err.value
    try:
        for k, start, end in zip(names, offsets, offsets[1:]):
            assert lib.opus_decoder_ctl(decoder, 4028) == 0  # OPUS_RESET_STATE
            frames = []
            while start < end:
                n = bank[start]
                start += 1
                assert n and start + n <= end, k
                pcm = np.empty(rate // 25, np.int16)
                count = lib.opus_decode(decoder, bank[start:start+n], n, C.c_void_p(pcm.ctypes.data), len(pcm), 0)
                assert count == len(pcm), k
                frames.append(pcm)
                start += n
            assert frames and start == end
            yield k, np.concatenate(frames) / 32768., rate
    finally:
        lib.opus_decoder_destroy(decoder)


def verify(target):
    cues = read_script()
    cast = json.loads((ART / 'cast.json').read_text())
    assert {cue['role'] for cue in cues.values()} == set(cast)
    for role in cast:
        assert sf.info(ART / 'refs' / (role + '.wav')).duration > 1
    counts = []
    for file, field in [('takes.inc','takeMs'), ('shift_voice.inc','voiceMs')]:
        txt = (target / 'generated' / file).read_text()
        row = re.search(field + r'\[\]=\{([^}]+)', txt)[1].split(',')
        counts.extend(map(int, row[1:] if field == 'voiceMs' else row))
    ms = dict(zip(FIRST + NIGHT, counts, strict=True))
    packets = 0
    for k, samples, rate in decode(target):
        actual = sf.info(AUDIO / (k + '.ogg')).duration
        assert 0 <= len(samples)/rate - actual < .05, k
        assert .0001 < np.mean(samples**2) and np.max(abs(samples)) < .9999, k
        if k in ms:
            assert abs(actual * 1000 - ms[k]) < 1, k
        packets += len(samples) // (rate // 25)
    print(f'{len(ms)} Mandarin cues, {len(cast)} voices, {len(YUE)} Cantonese cues, {packets} packets OK')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', nargs='?', type=Path, default=ROOT)
    verify(parser.parse_args().target)
