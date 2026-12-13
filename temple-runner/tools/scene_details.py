"""Bake the two wayfinding decals and the eight single-channel light sprites."""
import numpy as np
from PIL import Image, ImageDraw


def waymarks():
    sheet = Image.new('L', (64, 16))
    brush = ImageDraw.Draw(sheet)
    for inset, color in enumerate((112, 238, 227, 160)):
        left, right, top, bottom = inset, 31-inset, inset, 15-inset
        brush.polygon([(left+3,top),(right-3,top),(right,top+3),(right,bottom-3),
                       (right-3,bottom),(left+3,bottom),(left,bottom-3),(left,top+3)], color)
    brush.line([(5,3),(26,3)], 182)
    brush.line([(4,1),(27,1)], 8)
    for center in (4, 27):
        brush.polygon([(center,5),(center+2,7),(center,10),(center-2,7)], 232)
        brush.line([(center,7),(center,8)], 202)
    arrow = [(7,6),(16,6),(13,3),(18,3),(24,7),(18,12),(13,12),(16,9),(7,9),(9,7)]
    brush.polygon([(column,row+1) for column,row in arrow], 225)
    brush.polygon(arrow, 8)
    brush.line([(8,9),(17,9),(14,12),(18,12),(24,7)], 237)
    for origin in (35, 46):
        for inset, color in ((0,112),(1,164),(2,236)):
            brush.polygon([(origin+inset,inset),(origin+8,inset),(origin+16-inset,7),
                           (origin+8,15-inset),(origin+inset,15-inset),(origin+7+inset,7)],color)
        brush.line([(origin+4,2),(origin+8,2),(origin+14,7),(origin+8,13)],238)
        brush.line([(origin+5,2),(origin+8,2),(origin+13,6)],8)
    return np.asarray(sheet)


def effect_masks():
    vertical, horizontal = (np.mgrid[:128,:128]+.5)/64-1
    radius = np.hypot(horizontal,vertical)
    angle = np.arctan2(vertical,horizontal)
    fade = np.maximum(0, 1-radius**2)
    def ring(center, width):
        return np.exp(-((radius-center)/width)**2)
    def beam(across, along):
        return np.exp(-np.abs(across)*32-np.abs(along)*1.7)
    shadow = 192*fade**2
    glow = 146*np.exp(-5*radius**2)*fade
    spark = 225*(beam(horizontal,vertical)+beam(vertical,horizontal))
    spark += 96*(beam(horizontal+vertical,vertical)+beam(horizontal-vertical,vertical))
    spark = (spark+185*fade**12)*np.minimum(1,4*fade)
    rim = np.maximum(0,-vertical-horizontal*.45)
    shell = 12*fade+ring(.85,.103)*(32+48*rim)+ring(.87,.028)*(137+115*rim)
    shell += ring(.77,.017)*np.maximum(np.cos(3*angle+.51),0)**3*211
    ripple = 192*ring(.79,.034)+84*ring(.64,.018)+162*ring(.895,.04)*(np.cos(16*angle)>.67)
    mote = 247*fade**22+96*fade**3
    progress = np.clip((vertical+.98)/1.85,0,1)
    drift = .17*np.sin(7*progress)*(1-progress)
    body = (horizontal-drift)/(.045+.53*progress)
    flame = 302*np.maximum(0,1-body**2-((progress-.56)/.44)**4)**.65
    flame += 173*np.maximum(0,1-((horizontal+.21)/.16)**2-((vertical-.21)/.52)**2)
    sun = 84*fade**4+25*fade**2*(1+np.cos(12*angle)) + 124*ring(0,.15)
    atlas = np.hstack([shadow,glow,spark,shell,ripple,mote,flame,sun])
    return np.rint(np.clip(atlas,0,255).reshape(32,4,256,4).mean(axis=(1,3))).astype('uint8').tobytes()
