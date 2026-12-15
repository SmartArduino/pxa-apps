"""Bake wayfinding decals and single-channel light and skill sprites."""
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


def skill_masks():
    def beam(distance, width):
        return np.exp(-(distance/width)**2)

    def coverage(alpha):
        samples = np.clip(alpha,0,255).reshape(-1,4,64,4)
        return np.rint(samples.mean(axis=(1,3))).astype('uint8')

    vertical, horizontal = (np.mgrid[:256,:256]+.5)/128-1
    radius = np.hypot(horizontal,vertical)
    sector = np.abs((np.arctan2(vertical,horizontal)+np.pi/8)%(np.pi/4)-np.pi/8)
    rim = radius-.83
    jewel = np.abs(rim)+.82*sector
    ward = 78*beam(rim,.105)+215*beam(rim,.025)*np.clip((sector-.06)*20,0,1)
    ward += 188*beam(rim+.088,.017)*np.clip((sector-.18)*12,0,1)
    ward += 265*beam(jewel-.095,.024)+240*beam(jewel,.048)
    ward *= np.clip((.965-radius)*18,0,1)

    vertical, horizontal = np.mgrid[:192,:256]+.5
    across = np.abs(horizontal/128-1)
    vertical = vertical/96-1
    field = np.hypot((across-.22)/.65,vertical/.76)
    flux = 88*beam(field-1,.17)+210*beam(field-1,.04)
    flux += 195*beam(field-.76,.045)*np.clip((across-.41)*4,0,1)
    flux += 210*beam(field-1,.085)*beam(np.abs(vertical)-.45,.085)
    flux *= np.clip((across-.22)*4,0,1)*np.clip((.96-across)*16,0,1)

    wake = np.zeros_like(across)
    for tip, height, base in ((.95,-.88,-.13),(.86,-.31,.13),(.74,.22,.36),(.59,.68,.54)):
        along = np.clip((across-.11)/(tip-.11),0,1)
        taper = np.sin(np.pi*along)**.7
        spine = vertical-(base+(height-base)*along**2-.05*np.sin(np.pi*along))
        wake += (64*beam(spine,.15)+250*beam(spine,.021+.033*taper))*np.minimum(1,2*taper)
        wake += 124*beam(spine-.105*taper,.026)*taper
    wake *= np.clip((.94-np.abs(vertical))*10,0,1)
    return coverage(ward), coverage(flux), coverage(wake)
