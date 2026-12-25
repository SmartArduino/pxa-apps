"""Record Cantonese takes with ASLP-lab/Cosyvoice2-Yue-ZoengJyutGaai.

The GPU worker needs this file, dialogue.json, the voice references and model,
but no game code. Use an empty working directory for each recording session.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sys


SEEDS = {'hk': 14759, 'hk2': 95517, 'link': 41323, 'flow': 21347, 'extra': 22349, 'fresh': 87849,
         'cut': 29027, 'quick': 53667}


def export(folder):
    import shutil
    from bake_cantonese import root, script
    cast = json.loads((root/'tools/hk_cast.json').read_text())
    refs = folder / 'refs'
    refs.mkdir(parents=True, exist_ok=True)
    for role in cast['voices']:
        shutil.copyfile(root/'art/voice'/(role+'.wav'), refs/(role+'.wav'))
    lines = []
    for i, (role, text) in enumerate(script):
        selected = cast['takes'][i]
        if selected not in SEEDS:
            raise ValueError(f'Unknown take {selected}')
        lines.append(dict(role=role, yue=text, take=selected, reference=cast['voices'][role]))
    (folder/'dialogue.json').write_text(json.dumps(lines, ensure_ascii=False, indent=1)+'\n')


def reading(line, mode):
    text = line['yue']
    if mode == 'hk2':
        from opencc import OpenCC
        text = OpenCC('t2s').convert(text)
    if mode in ('link', 'flow', 'fresh', 'quick'):
        # Merge short beats for uninterrupted replies. Keep the punctuation
        # on screen, including the ellipsis during the radio closeup.
        text = text.replace('，', '').replace('。', '，').replace('！', '，').replace('……', '，').rstrip('，')
        if not text.endswith('？'):
            text += '。'
    return text


def prepare(source, target):
    """Make an inference copy for CosyVoice's strict state_dict loader."""
    import torch
    weights = torch.load(source/'llm.pt', map_location='cpu', weights_only=True)
    # The training checkpoint stores two counters beside the actual tensors.
    for key in ('epoch', 'step'):
        if key in weights and isinstance(weights[key], (int, float)):
            del weights[key]
    target.mkdir(parents=True, exist_ok=False)
    for name in ('cosyvoice2.yaml', 'campplus.onnx', 'flow.pt', 'hift.pt',
                 'spk2info.pt', 'speech_tokenizer_v2.onnx', 'CosyVoice-BlankEN'):
        (target/name).symlink_to((source/name).resolve(strict=True))
    torch.save(weights, target/'llm.pt')


def record(opts):
    import numpy as np
    import soundfile as sf
    import torch
    import torchaudio

    source = opts.source.resolve()
    sys.path[:0] = [str(source), str(source/'third_party/Matcha-TTS')]
    from cosyvoice.cli.cosyvoice import CosyVoice2
    from cosyvoice.utils.common import set_all_random_seed

    cache = opts.cache.resolve()
    lines = json.loads((cache/'dialogue.json').read_text())
    indexes = opts.lines if opts.lines is not None else list(range(len(lines)))
    model = opts.model.resolve()
    torch.set_num_threads(4)
    # CosyVoice reads its frontend assets relative to the source tree.
    os.chdir(source)
    # Keep the colloquial script intact. Do not fetch a Mandarin normalizer
    # at model startup when all inference calls disable its text frontend.
    blocked = [key for key in ('wetext', 'ttsfrd') if key not in sys.modules]
    try:
        for key in blocked:
            sys.modules[key] = None
        engine = CosyVoice2(str(model), fp16=False)
    finally:
        for key in blocked:
            del sys.modules[key]

    def read(path, **_):
        x, sr = sf.read(path, dtype='float32', always_2d=True)
        return torch.from_numpy(x.T.copy()), sr

    # WAV only. Avoid the optional FFmpeg/TorchCodec dependency of TorchAudio.
    previous = torchaudio.load
    torchaudio.load = read
    try:
        for i in indexes:
            line = lines[i]
            role = line['role']
            for mode in opts.mode or [line['take']]:
                output = cache / mode
                output.mkdir(exist_ok=True)
                wav = cache/'refs'/(role+'.wav')
                cue = line['reference']
                text = reading(line, mode)
                seed = SEEDS[mode]+31*i
                stamp = hashlib.sha256(wav.read_bytes() + f'{seed}|{cue}|{text}'.encode()).hexdigest()
                target = output/f'yue{i:02d}.wav'
                marker = target.with_suffix('.sha256')
                if target.exists() and marker.exists() and marker.read_text().strip() == stamp:
                    continue
                set_all_random_seed(seed)
                options = dict(stream=False, speed=1., text_frontend=False)
                if mode == 'flow':
                    waves = engine.inference_cross_lingual(text, str(wav), **options)
                else:
                    waves = engine.inference_zero_shot(text, cue, str(wav), **options)
                x = np.concatenate([v['tts_speech'].detach().cpu().numpy().reshape(-1) for v in waves])
                if not np.isfinite(x).all() or np.max(abs(x)) < .001:
                    raise ValueError(f'Silent or invalid take {mode} {i}')
                sf.write(target, x, engine.sample_rate, subtype='PCM_24')
                marker.write_text(stamp+'\n')
                print('TAKE', mode, i, role, len(x)/engine.sample_rate, text, flush=True)
    finally:
        torchaudio.load = previous


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('cache', type=Path)
    p.add_argument('--export', action='store_true', help='Prepare the script, without running the model')
    p.add_argument('--prepare', action='store_true', help='Prepare an inference copy under CACHE/inference')
    p.add_argument('--source', type=Path)
    p.add_argument('--model', type=Path)
    p.add_argument('--mode', choices=tuple(SEEDS), nargs='+')
    p.add_argument('--lines', type=int, nargs='+')
    args = p.parse_args()
    args.cache.mkdir(exist_ok=True, parents=True)
    if args.export:
        export(args.cache)
    elif args.prepare and args.model:
        prepare(args.model, args.cache/'inference')
    elif args.model and args.source:
        record(args)
    else:
        p.error('Use --export or specify --model and --source')
