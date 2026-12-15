"""Native 16 x 28 farmer art for the shared 24 x 32 limb rig."""
from PIL import Image

COLORS = {
    '#': '3c2925', 'k': '563122', 'c': '774329', 'm': '995836', 'h': 'c47d49',
    'e': '372627', 'r': 'e18b63', 's': 'e9a875', 'f': 'ffdaa6', 'p': 'fff2c9',
    'g': '6e7844', 'a': 'a5b16c', 't': 'd7d895', 'y': 'f2b04b',
    'n': '313246', 'b': '414967', 'd': '586788', 'u': '8499ac',
    'v': 'bac783', 'w': 'c87837',
}

HEADS = {
    'south': """
......###.......
....##mmm###....
..##cmhhmmmm#...
.#cmhhmmcmhmm#..
.#mhmmmccmmcmc#.
#cmmccmmccmccc#.
#cckcmckccckcck#
#ckccksscksskkc#
.#kkssffkfffsk#.
.#skfeffffefsk#.
.#rsfeffffefsr#.
..#srrffffrrs#..
...#ssffffss#...
....##ssss##....""",
    'north': """
.......###......
....###mmm##....
...#mmhhmmcm##..
..#mhhmmmmmmmc#.
.#cmmmmccmhhmc#.
.#mcmcccmcmmccc#
#cccmcmcccmcmck#
#kcccmcccmccckk#
.#kccckcckccck#.
.#kkcckcckcckk#.
.#skkkckkckkks#.
..#rkkckkkckr#..
...##kkckkk##...
.....##ss##.....""",
    'east': """
......####......
....##mmmm##....
...#cmhhmmmm#...
..#cmhhmmccmm#..
.#ccmmmcmhhmmc#.
.#cmccmmcmmmcck#
#kccmccccckccck#
#ckcckcckksskk#.
.#kckkkckfffsk#.
.#kkkssckffef#..
..#ckrskfffef#..
..#kkkksffrrfs#.
...#kkkssfffs#..
....##csssss#...""",
}

BOB = {
    'south': """
.....######.....
...##mmhhmm##...
..#mmhhmmmhmm#..
.#cmhhmmccmmmc#.
.#mmmmmcccmhmc#.
#cmccmmcckccmpc#
#ccmmcckckkkpyp#
#cmcckksscksspc#
#cckssffffsffkc#
#ckkfeffffefskk#
#ckkfeffffefskk#
#ckkrrffffrrskc#
#kckssffffsskkc#
.#kk##ssss##kk#.""",
    'north': """
.....######.....
...##mmhhmm##...
..#mmhhmmmhmm#..
.#cmhhmcccmmmc#.
.#mmmmmcccmhmc#.
#cpmcmmcccccmmc#
#pypmccmccmccmc#
#cpccmccmccmcck#
#cccmcccmcckcmk#
#kmckcckmcckcck#
#kcckcckccckcck#
#kcckcckckkckck#
#kkckkkkckckkkk#
.#kk########kk#.""",
    'east': """
.....######.....
...##mmhhmm##...
..#mmhhmmmhmm#..
.#cmhhmmccmmmc#.
.#mmmmmcccmhmc#.
#cmccmmcpccmmck#
#ccmmccpypkccck#
#cmcckkcpksskk#.
#cckccckcfffsk#.
#ckccckkcffef#..
#ckcckckcffef#..
#kccckkkcfrrfs#.
#kkckkckcsffs#..
.#kk##kkksss#...""",
}

FRONT = """
...##dvvvvd##...
..#taadggdaag#..
..#agdudddbdg#..
..#ggybddbygg#..
..#ssdbddbbss#..
..#fsdbuubbsf#..
..#rsnbbbbnsr#..
...##dbnnbd##...
....#dbnnbd#....
....#bbnnbb#....
....#uunnuu#....
....#wc##cw#....
...#mcc##ccm#...
...#####.####..."""

BACK = """
...##dggggd##...
..#tadgaagdta#..
..#aadggggdaa#..
..#ggbduudbgg#..
..#ssdbddbbss#..
..#fsdbbdbbsf#..
..#rsnbbbbnsr#..
...##dbnnbd##...
....#dbnnbd#....
....#bbnnbb#....
....#uunnuu#....
....#wc##cw#....
....#cc##cc#....
....####.###...."""

SIDE = """
.....#agvvv#....
....#taagdba#...
....#aaagddb#...
....#ggggbyb#...
....#sss#dbb#...
....#sff#bdb#...
....#sff#bbb#...
....#rss#bbn#...
.....###dbbn#...
......#dbbbn#...
......#uuuun#...
......#mwwcw#...
......#cckcmc#..
......#######..."""

def farmer(direction, female=False):
    facing = 'east' if direction == 'west' else direction
    head = (BOB if female else HEADS)[facing]
    body = {'south': FRONT, 'north': BACK, 'east': SIDE}[facing]
    colors = COLORS.copy()
    if female:
        colors.update({'c':'954331','m':'c4643b','h':'efab60',
                       'g':'b98454','a':'e9c488','t':'fff1c3','v':'f7dfae'})
    return character_grid(direction, head, body, colors)


def character_grid(direction, head, body, colors):
    """One pixel per stitch. All six characters use the same eye and foot lines."""
    palette = {key: (*bytes.fromhex(value),255) for key,value in colors.items()}
    result = Image.new('RGBA',(24,32))
    rows = head.strip().splitlines() + body.strip().splitlines()
    assert len(head.strip().splitlines()) == 14 and len(rows) == 28
    for row, line in enumerate(rows):
        assert len(line)==16,(direction,row,line)
        for column, symbol in enumerate(line):
            if symbol != '.':
                result.putpixel((4+column,2+row),palette[symbol])
    if direction == 'west':
        result = result.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    return result
