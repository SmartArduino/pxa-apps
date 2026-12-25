"""Offline casting and directed takes. Use each stage in its own model environment."""
import argparse
import re
import sys
from pathlib import Path
from bake_cantonese import script, root

ROLES = {'Tong': ('阿远，别光顾着跑啊。奶茶我给你留着，回头记得过来拿。',
          '28岁香港冰室女伙计，声音清澈、灵动、略带沙质的中高音，有亲切的笑意，招呼相熟的街坊，先逗他再叮嘱他说正事。'),
 'Yuan': ('什么？船还没开？我妈还在等我吃饭呢。先别收摊，我过去看一眼。',
          '23岁香港男速递员，清亮有弹性的青年男声，语速稍快，刚跑进冰室，气息微喘，惊讶转为担心，自然生活化的口语。'),
 'Hai': ('先别碰，刚才这里都快烧起来了。哎，这回真是我想得太简单了。',
         '五十多岁的香港码头工头，男性，粗粝低沉，带颗粒感，嗓子沙哑，刚开始有点急，后半句压低声音，心虚又懊恼。'),
 'Lin': ('你呀，怎么又来买保险丝了？给我瞧瞧，这一回，又是哪儿烧了？',
         '六十多岁街坊电器铺的男掌柜，笑起来很和气，声音稍尖细、温暖，有点鼻音，带着老年人特有的气声，玩笑里透着关切。'),
 'Dispatch': ('西环车队，听到请回话。沿海的路已经封了，你们从上面那条路过去。',
              '三十多岁女性调度员，低而清楚的女中音，沉稳利落，声音靠前，语速快而果断，像在嘈杂的办公室里对同事说话。')}
NOTES = ['亲切带笑，叫住熟客', '着急，边喘气边回话', '收起玩笑，赶紧提醒', '一下子愣住了，担心又无奈', '低声认真解释', '语气柔和，安慰他', '大声提醒，关心',
 '半信半疑地追问', '疲惫压低声音', '质疑', '压低声音，神秘', '说得清楚，交代', '叮嘱', '低声急促', '严肃干练', '急着追问', '熟络地打趣',
 '边想边问', '自豪地笑着说', '简短确认', '耐心提醒', '轻声抱怨', '松一口气', '小声读字，突然明白', '惊讶', '难以置信', '疑惑地问', '下定决心',
 '压低声音', '意识到事情不对', '急促地打电话', '焦急提醒', '爽快', '松一口气', '疑惑', '低声说出真相', '恍然大悟', '发愁', '为难地问',
 '平静叮嘱', '冷静', '冷静', '急切', '坚决', '疲惫地认错', '确认，轻声问', '干脆利落', '认真承诺', '和蔼地说', '开心，带笑意', '很有把握',
 '爽快', '喜悦，催促', '紧张地提醒', '焦急地问', '迅速交代', '果断', '强压着怒气质问', '低声犹豫', '恍然大悟', '自嘲地叹气']
# Cantonese prompts are performances of these same original, synthetic voices.
REFERENCE = {'Hai':47, 'Tong':52, 'Lin':16, 'Dispatch':53, 'Yuan':54}
CHINESE = re.findall(r'\{\s*\w+,\s*\w+,\s*U"([^"]+)",\s*U"[^"]+"\s*\}',(root/'story.hpp').read_text())
assert len(CHINESE)==len(script)==len(NOTES)


def model_qwen(folder):
    import torch
    from qwen_tts import Qwen3TTSModel
    return Qwen3TTSModel.from_pretrained(str(folder),device_map='cuda:0',dtype=torch.bfloat16,
                                          attn_implementation='sdpa',local_files_only=True)


def cast(args):
    import soundfile as sf
    import torch
    tts = model_qwen(args.model)
    for i,(role,(text,style)) in enumerate(ROLES.items()):
        output = args.cache/(role+'.wav')
        if output.exists():
            continue
        torch.manual_seed(3950+i)
        samples,rate = tts.generate_voice_design(
            text=text,language='Chinese',instruct=style+'录音干净，近距离说话，有自然呼吸与停顿，避免朗诵和播音腔。',
            max_new_tokens=220)
        sf.write(output,samples[0],rate)


def direct(args):
    import torch
    import numpy as np
    import soundfile as sf
    import torchaudio
    sys.path[:0] = [str(args.source),str(args.source/'third_party/Matcha-TTS')]
    from cosyvoice.cli.cosyvoice import CosyVoice3
    from cosyvoice.utils.common import set_all_random_seed
    # Only the local WAV reference reader needs this compatibility shim on
    # TorchAudio builds without TorchCodec. Restore it on exiting the stage.
    def read(path, **_):
        x,rate = sf.read(path,dtype='float32',always_2d=True)
        return torch.from_numpy(x.T.copy()),rate
    torch.set_num_threads(4)
    tts = CosyVoice3(str(args.model),fp16=False)
    prior = torchaudio.load
    try:
        torchaudio.load = read
        for folder,prefix,seed,accent in (('raw','yue',12107,'请用广东话表达。'),
                                         ('raw','take',12184,'请用普通话表达。'),
                                         ('alt','yue',53100,'请用广东话表达。')):
            sub = args.cache/folder
            sub.mkdir(exist_ok=True)
            for i,(role,line) in enumerate(script):
                path = sub/f'{prefix}{i:02d}.wav'
                if path.exists():
                    continue
                note = (NOTES[i]+'。') if folder=='raw' else ''
                prompt = 'You are a helpful assistant. '+accent+note+'<|endofprompt|>'
                set_all_random_seed(seed+17*i)
                chunks = tts.inference_instruct2(line if prefix=='yue' else CHINESE[i],prompt,
                    str(args.cache/(role+'.wav')),stream=False,speed=1.,text_frontend=False)
                x = np.concatenate([c['tts_speech'].detach().cpu().numpy().reshape(-1) for c in chunks])
                sf.write(path,x,tts.sample_rate)
    finally:
        torchaudio.load = prior


def retake(args):
    import soundfile as sf
    import torch
    from bake_performances import CUTS
    tts = model_qwen(args.model)
    refs = {}
    for i,(role,text) in enumerate(script):
        folder = CUTS[i]
        if folder in ('raw','alt'):
            continue
        seed,temp = {'qt':(2759,.76),'pickup':(5714,.86),'revised':(9347,.76)}[folder]
        path = args.cache/folder/f'yue{i:02d}.wav'
        path.parent.mkdir(exist_ok=True)
        if path.exists():
            continue
        if role not in refs:
            j = REFERENCE[role]
            sample = sf.read(args.cache/'raw'/f'yue{j:02d}.wav',dtype='float32')
            refs[role] = tts.create_voice_clone_prompt(ref_audio=sample,ref_text=script[j][1])
        torch.manual_seed(seed+i)
        data,sr = tts.generate_voice_clone(text=text,language='Chinese',voice_clone_prompt=refs[role],
                                          max_new_tokens=86,temperature=temp,non_streaming_mode=True)
        sf.write(path,data[0],sr)


if __name__=='__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('stage',choices=('cast','direct','retake'))
    ap.add_argument('cache',type=Path)
    ap.add_argument('model',type=Path)
    ap.add_argument('--source',type=Path,help='CosyVoice source with Matcha-TTS submodule')
    args = ap.parse_args()
    if args.stage=='direct' and not args.source:
        ap.error('direct requires --source')
    args.cache.mkdir(parents=True, exist_ok=True)
    dict(cast=cast,direct=direct,retake=retake)[args.stage](args)
