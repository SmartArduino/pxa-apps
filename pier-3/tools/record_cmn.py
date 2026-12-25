"""Offline studio for the Mandarin dub. Only original synthetic cast references are used."""
import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

def render():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("studio", type=Path)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--takes", nargs="+")
    parser.add_argument("--variant", type=int, help="override the selected performance seed")
    parser.add_argument("--method", choices=["direct","guided","plain"], default="guided")
    args = parser.parse_args()
    studio = args.studio.resolve()
    src = args.source.resolve()
    model = args.model.resolve()
    sys.path[:0] = [str(src), str(src / "third_party/Matcha-TTS")]
    art = Path(__file__).resolve().parents[1] / "art/voice/cmn"
    studio.mkdir(exist_ok=True, parents=True)
    os.chdir(src)
    import numpy as np
    import torch
    import soundfile as sf
    import torchaudio
    # The script is normalized before recording and contains phonetic tokens.
    # Avoid downloads for the optional multilingual front end.
    sys.modules["wetext"] = None
    from cosyvoice.cli.cosyvoice import CosyVoice3
    from cosyvoice.utils.common import set_all_random_seed
    def read(path, **_):
        x, rate = sf.read(path, dtype="float32", always_2d=True)
        return torch.from_numpy(x.T.copy()), rate
    torch.set_num_threads(3)
    engine = CosyVoice3(str(model), fp16=False)
    torchaudio.load = read
    lines = json.loads((art / "lines.json").read_text())
    refs = json.loads((art / "cast.json").read_text())
    for name in args.takes or lines:
        line = lines[name]
        variant = line['variant'] if args.variant is None else args.variant
        out = studio / (args.method + str(variant))
        out.mkdir(exist_ok=True)
        role, text, style = line['role'], line.get('read', line['say']), line['direction']
        ref = art / 'refs' / (role + '.wav')
        seed = int(hashlib.sha256(f'03cn/{name}/{variant}'.encode()).hexdigest()[:7],16)
        key = [role,text,style,refs[role],args.method,seed,hashlib.sha256(ref.read_bytes()).hexdigest()]
        stamp = json.dumps(key, ensure_ascii=False)
        dst = out / (name+'.wav')
        meta = dst.with_suffix('.json')
        if dst.is_file() and meta.exists() and meta.read_text()==stamp:
            continue
        set_all_random_seed(seed)
        prompt='You are a helpful assistant.'
        if args.method != "plain":
            prompt += ' 请用普通话说，'+style+'。'
        prompt += '<|endofprompt|>'
        if args.method == "direct":
            itr = engine.inference_instruct2(text,prompt,str(ref),stream=False,text_frontend=False)
        else:
            itr = engine.inference_zero_shot(text,prompt+refs[role],str(ref),stream=False,text_frontend=False)
        audio = np.concatenate([p['tts_speech'].cpu().numpy().reshape(-1) for p in itr])
        sf.write(dst,audio,engine.sample_rate)
        meta.write_text(stamp)
        print("TAKE",name,role,round(len(audio)/engine.sample_rate,2),text,flush=True)

if __name__=='__main__':
    render()
