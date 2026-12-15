# SPDX-License-Identifier: MIT
"""Original inventory art in game pixels. Each row starts at the left edge.

The templates describe the fill. Reserve a pixel on all sides for a continuous
stair-stepped outline before compiling to the same RGB565 spans as the tools.
Dots are transparent, # marks interior seams. No runtime outline pass.
"""
from PIL import Image

PALETTE = {
    '#': '462736', 'K': '632f32', 'B': '8f472b', 'b': 'c37840', 'a': 'edab61',
    'w': 'fffefa', 'c': 'fff1ce', 's': 'f9d99b', 'd': 'd3986b', 'h': 'aa6853',
    'D': '244632', 'G': '476726', 'g': '70952d', 'l': 'a4c841', 'q': 'e4ec78',
    'Y': 'ffe24c', 'y': 'ffb233', 'o': 'f67d24', 'O': 'be491d',
    'p': 'ffbda5', 'P': 'f47c73', 'r': 'f74a3e', 'R': 'c62532', 'A': '871e39',
    'L': 'ffdcfa', 'v': 'ea96ef', 'u': 'bb56b8', 'U': '76368d', 'V': '482657',
    'i': 'd9f6f7', 't': '97d8e5', 'T': '4092b1', 'J': '354a74',
    'H': 'cfd4d6', 'x': '9b9eb4', 'X': '656582', 'Z': '3d3958',
    'F': 'c1ebcc', 'f': '8ac4ae', 'e': '558781', 'E': '32535f',
}

# Preserve distinct shapes and waxy highlights at 1x, even on pale bag paper.
GOODS = {
'seed_pouch': """
.ds..ds.d
..scsccs
..RRrrRR
...dssd
..cwcscs
..cccsccd
.cwccclGd
.cqGcgGss
cscggGcsd
ccscGcssd
scccsssdd
.ddssddh""",
'river_fish': """
....TTTTJ
...TttttTJ
..ttiiittTJ..T
.tiwiiiiittTTt
ti#iiiitttTTtT
iwictititTtTt
HciwciiiJX.TtT
.xxHciiHX..TtT
...XXXX.....TJ
.....JT""",
'timber': """
......bbbbb
.....bccsbbB
....bacssbBB
...BbbbabBBB
..sssBBBbbbB
.scacsBKcbBKK
acbbasKcscbBK
asbcasBccsbbK
baaasKsaasbB
.bbBKbsssbB
.....bbbbb""",
'quarry_stone': """
....HHxx
...HiHHxxX
..HiHHxxxXX
..HHxxxxXXZ
.xxxxXX#HiHx
HHHXXZ#iHHxxX
iHHxx#HxxxxXZ
xxxXX#xXXXXZZ
.XXZZ#XXXXZZ
......ZZZZ""",
'apple': """
.....B..lg
.....B.llgG
.....KbggG
..rrrBRRrr
.ropPrRrrrR
roccprrrrrR
rpwprrrrrrR
rrrrrrrrrRA
RrrrrrrrRRA
.RrrrrrRRA
.RRrrRRRRA
..AAA.AAA""",
'porcini': """
....abbbB
..saaabbBBB
.acsabbBbBBK
acsabbbbbbBK
aabbbbbbBBKK
bbBBKKKKKKBK
.BKhdddshKK
...Bsssdh
...scwcsd
...wcccsd
...sccsdh
....dddh""",
'berries': """
........B
gllg...B.llg
.Gglg.Gllqg
..GGGgggGG
.uvU.G.UvU
uLUUUuuvUUU
uUUvuLuUVV
.VuUuuVUvV
.vuUVUuUVV
.uUVvuUVV
..VVuUVV
....VV""",
'stew': """
....bgg..bb
..gglyOgoybb
.bslgOrGyoyab
baayoYocyObbab
hbsasysabsashh
HsdddddddddssH
.XHwwHHHHwwHX
.XiiHxxHHixXJ
..XXxHHHxXXJ
...JXXXXXXJ
....JJJJJJ""",
'preserves': """
..RppRRpR
.rwpprPprR
RrRrrRrRrR
.KsyyyysK
..KRRRAK
.RrppRrRA
RrwrRRRRRA
RrwRsssaRA
RrpRclcsRA
RrRRsrrsRA
ARRRAaaARA
..AAAAAA""",
'greens': """
.......qll
..lgl.lqlgG
.lqlgGlglgG
.lglgGggG.ll
..gGlglGlqgG
glggGgGllgG
lqllggggGG
.glGgGGll
...DgGlgG
..lqgDDG
..lgG
..gG""",
'mint': """
.......lg
......lqlG
..qlg.glgG
.lqllgGgG
..llgGg.llg
....GlglqlgG
..lgGggggG
.glqgGgGG
.lggGg.llg
..GGlGgllG
....g.GGG
...gG""",
'hazelnut': """
.........lg
.......lqlg
.....gGllGG
...llggGGG
.sabGgggGb
acaaBB#ssab
bsabK#awsaab
.bBB#bsaaabb
..KK.BaabbB
......BBBB""",
'daikon': """
........lg
.....lg.qlg
.....qlglG
.....GggGlg
....ssdG.gG
...cwcsd
..cwccsd
..wccsd
.cwcsd
.ccsd
.ss
s""",
'shell': """
.....ppp
..cpppPPpcp
.pwppPcpPppp
cwcpPpwpPpPpp
ppwPPpcpPwpPp
PpccPpppPcPPp
.PppPppPpPPp
..PhpppPPhP
...hPppPhh
..ppPhhhPpp""",
'chicken_egg': """
...sss
..cwcsc
.cwwcccs
.cwccccs
cwwccccss
cwcccccsh
ccccccssd
sccccsssd
scccsssdd
.dsssddh
..dddhh""",
'duck_egg': """
...FFF
..FwFFF
.iwwFfFF
.iwiFFFf
iwiiFFffF
iwiFfFFff
iiFFFFffe
FFFFFfffe
fFffFffee
.ffffeeE
..eeeEE""",
'milk': """
..tTTTJ
..TtTTJ
..iiHxx
.iwwiHHx
iwciiiHHx
iwwccccsH
iwcTTTcsH
icTTiTTsH
icTTtTssH
Hccsssddx
Hsssssddx
.xHHHHxx""",
'ewe_milk': """
...sgggG
...glgGG
...csddhdd
...iwwHh..b
..ccwcsd..b
.cwwcccsdh
cwwcccscss
cwccccsssd
scscssssdd
.dddddddh
..hbbbbh""",
'wool': """
.....css
..ccswccssc
.cwwccwccscc
cwccscscwwcs
cwcssccwccss
sccscwwccccd
.cscwccscss
.scsscscwcsd
..dsccssssd
....sdddhc
........dd""",
'pork': """
..........cc
..........sc
.........sd
....phhhsd
..pccppPp
.pwprrrPcp
pwPrrrPrPp
pcPrrPrrpp
PcpPPrrRP
PppprRRP
.pPpPPh
..hh""",
'cave_cap': """
...rrrR
.prwcprR
rrrccrrRr
rpRrrrpRR
rcprrRrrR
RRRKKhKR..Pp
.KsccsK.rpwrR
..scwshRrrrrR
..cwcsdRKhKK
..cccsd.scsh
..sssdd.scsh
...ddh...dh""",
'glowroot': """
.qlg...lql
lqlgG.lqlgG
.ggGgGggGG
..GGglG
...sysy
..YccYya
.YwcYYyya
.YYYyyaab
.ayayabbB
..bbbbBh
.b..h..b
....B""",
'jelly': """
....ll
..lqqllg
.lqwqlglg
lqwqlglggg
lqlgggggggG
llgggglllgG
lgGgggllqgG
.gGggggggG
..ggGGGGG""",
'bait_jar': """
..yyysyy
.ysayaysy
.bbbBBbbb
..ssccsd
.cwcpsssb
.cPrrrpsb
.cPRsPrrb
.csdprRPb
.scPrrPsb
.hsssssdb
..bbbbbB""",
'scrap_tin': """
....HHH
...HxxXxXX
..XZZZZZXX
..iHHxxXXJ
..HtxTxXX
..xHTeTTX
.xHteTTXX
.HttTeTX
.XHTXJTXX
..HHxxXx
....XXX""",
'turnip': """
....lg
.lg.qlG.lg
lqlGggDlqlg
.glggGgllgG
..GGGgGGG
..cwccccs
.scwwccccd
.swccccssd
.scccsspPh
..ppppPPh
....pPh
.....P""",
'potato': """
.....cw
....cYwc
.glg.wG.lg
lqllgGGlqlg
.gggGglggG
...Gaabb
..ascaabB
..bsabh#sa
.sabBh#acasb
csaa#baaabBb
asbbB#bbbBB
.BBB..BBB""",
'tomatoes': """
..llg..GggG
..gGgGglG
.rogR.GgRrr
rpcrrr#rcprR
rrrrrR#rrrRR
RrrrRR#RrrRA
.RRAA.g.AAA
...rGrrR
..rpcrrrR
..rrrrrRR
..RrrrRRA
...RRAAA""",
'pumpkin': """
......gG.ll
...g..gGllg
..gglGGgGG
..oyaYyaoo
.oyaYyoyyao
oyoyyyoyyoyO
oyoyyyoyyoyO
yooyyyoyyooO
oooyyyooyooO
OoooyoOoooOO
.OoooOOooOO
..OOO..OOO""",
}

# These two eggs have a little sprout above the shell. Bake it into the
# silhouette so it cannot erase the shell contour when held above the farmer.
for egg in ('chicken_egg', 'duck_egg'):
    shell = GOODS[egg].strip().splitlines()
    GOODS['fertile_'+egg] = '\n'.join([
        '.....lg..ql', '......gGlgG', '...sss#GG' if egg=='chicken_egg' else '...FFF#GG',
        *shell[2:],
    ])

# Ore at bag scale uses distinct crystal faces and metal highlights.
# The 22x19 scene stones retain their own high-detail artwork.
ORE = """
.....xX
...HxXZ0
..xxXZZZ0
..XXZ3210X
.xZ343210X
HHX3210ZXXZ
xX000ZZxxxX
ZXZXZXZXXZZ
.XXxXZ#XZZX
.ZXXZ#ZZZZ
...ZZ"""
for name, ramp in {
        'coal':'#ZZXx','copper':'KObac','iron':'ZXxHw','gold':'BOyYw'}.items():
    GOODS['vein_'+name+'_icon']=ORE.translate(str.maketrans('01234',ramp))

GOODS['vein_amethyst_icon']="""
.....L
....Lvu
....vvuU
...Lvvuu
..uUvuUUV
.LvUuuUVvL
.vuUUUVuvuU
.UUVUVvuUUU
..VV#XUVVV
.XXxXZZXXZ
.ZXXZZZZZ"""

def goods():
    """Expand the native palette recipes into sprites for build_sprites."""
    colors = {key: tuple(bytes.fromhex(rgb))+(255,) for key,rgb in PALETTE.items()}
    for name,art in GOODS.items():
        rows=art.strip().splitlines()
        w,h=max(map(len,rows))+2,len(rows)+2
        # The 27px bag cell leaves 14 rows above the gap and 8px count.
        assert w<=16 and h<=14, (name,w,h)
        body={(x+1,y+1):value for y,row in enumerate(rows)
              for x,value in enumerate(row) if value!='.'}
        surface=Image.new('RGBA',(w,h))
        edge=colors['#']
        for x,y in body:
            for dx,dy in ((-1,0),(1,0),(0,-1),(0,1)):
                if (x+dx,y+dy) not in body:
                    surface.putpixel((x+dx,y+dy),edge)
        for point,symbol in body.items():
            surface.putpixel(point,colors[symbol])
        yield name,surface
