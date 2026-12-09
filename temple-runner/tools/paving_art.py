"""Original staggered causeway masonry. Pack the base texture and its two filtered levels."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageChops, ImageOps


def paving(theme, palette):
    rgb = [((v >> 11)*255//31, ((v >> 5)&63)*255//63, (v&31)*255//31) for v in palette]
    pixels_out=bytearray(256*112)
    for variant in range(2):
        # Re-use the same wear field at each resolution. Only the mineral and
        # vegetation ramps change between the three sections of the causeway.
        source = Image.open(Path(__file__).resolve().parents[1]/'resources/valley/causeway.webp').convert('RGB')
        if variant:
            source = ImageChops.offset(ImageOps.flip(source), source.width//3, source.height//3)
        stone = np.asarray(source.resize((128,64), Image.Resampling.LANCZOS), dtype=float)
        y,x = np.mgrid[:64,:128]
        luma = stone @ [0.30,0.59,0.11]
        edge = (abs(x-63.5)/63.5)**2
        # Raised, exposed stone catches the light while damp moss collects in
        # recessed mortar, especially outside the polished footpath.
        grain = (luma-117)/52
        pockets = np.sin(x*.13+y*.09+variant)+np.cos(y*.19-x*.07)
        shade = np.clip(.52+grain*.29-edge*.10,0,1)
        if theme == 1:
            idx = 240+np.rint(15*shade)
        else:
            idx = 16+2*np.rint(23*np.clip(shade-(.085 if theme==2 else 0),0,1))
        if theme==0:
            moss=(luma < 70+57*edge+7*pockets) & (pockets+1.6*edge>-.22)
            idx[moss]=64+2*np.rint(5+12*shade[moss])
        src = idx.astype('uint8').tobytes()
        candidates=sorted(set(src))
        for step,y0 in [(1,0),(2,64),(4,96)]:
            w,h=128//step,64//step
            for y in range(h):
                at=(y0+y)*256+variant*w
                if step==1:
                    pixels_out[at:at+w]=src[y*128:y*128+w]
                    continue
                for x in range(w):
                    block=[rgb[src[(y*step+j)*128+x*step+i]] for j in range(step) for i in range(step)]
                    avg=[sum(pixel[c] for pixel in block)/len(block) for c in range(3)]
                    pixels_out[at+x]=min(candidates,key=lambda n:sum((v-u)**2 for v,u in zip(rgb[n],avg)))
    return pixels_out
