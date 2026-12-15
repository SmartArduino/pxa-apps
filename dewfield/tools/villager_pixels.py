# SPDX-License-Identifier: MIT
"""Four neighbours in the farmer's native grid. Views are front, side and back."""
from farmer_pixels import COLORS, character_grid

# Colours for hair (kcmh), sleeves (gat), cloth (nbdu), trim (v) and boots (w).
# Skin, facial features, dark ink and brass fasteners are shared with the player.
SEED_KEEPER = (
    dict(k='542639', c='793733', m='ac5034', h='e6894b',
         g='b27446', a='f1ba77', t='fff1bb', v='e45045',
         n='245346', b='327460', d='61a36b', u='bbd876'),
    ("""
.....#######....
...##mmhhmmm#...
..#cmhhhmccmm#..
.#cmhhmmckccmc#.
.#mmmmmckmmccm#.
#cmcccmkchmmcck#
#ccmmckskccmckk#
#ckckssffskkkck#
#kkcsfffffffsck#
.#ckfeffffefsk#.
.#mkfeffffefsk#.
.#ckrrffffrrsk#.
.#mmssffffsskm#.
..#ck#ssss#kk#..""", """
.....#######....
...##mmhhmmm#...
..#cmhhhmccmm#..
.#cmhhmmckccmc#.
.#mmmmmckmmccm#.
#cmcccmmccmmcck#
#ccmmcckccckkkk#
#ccckkkccksskk#.
.#kcmccksfffsk#.
.#cmcskksffef#..
.#mckrskfffef#..
.#ckkkksffrrfs#.
.#mmkkcssfffs#..
.#ck##kkssss#...""", """
....#######.....
...#mmhhmmm##...
..#mmhhmmcmmm#..
.#cmhhmmmcmmmc#.
.#mmmmcckmmcmm#.
#cmccmmckcmmcmc#
#ccmmccckccmmcc#
#cmccckckckccmc#
#ckccckkkkccckc#
.#cckkmmmmkkcc#.
.#mkccckkccckm#.
.#cmkkkkkkkkmc#.
.#kmc######cmk#.
..#ck#ssss#kc#.."""),
    ("""
..#vd#attt#dv#..
..#mmdbttbdmm#..
..#ckdbyybdkc#..
..#atnbddbnat#..
..#gadbttbdag#..
..#fsdtpytbsf#..
..#rsdutttbsr#..
...##dduudb##...
...#bdddddbb#...
..#bndududbnn#..
..#nnnnnnnnnn#..
....#mw##wm#....
...#wcc##ccw#...
...#####.####...""", """
.#vd##gattd#....
.#mm#tttgdba#...
.#ck#ttagdby#...
..#k#aaa#ndt#...
...##ggg#bdt#...
....#sff#bdu#...
....#sff#bdud#..
....#rss#bddb#..
....####bbddb#..
...#nddbddudbb#.
...#nnnnnnnnnn#.
......#wmccw#...
......#cckcmc#..
......#######...""", """
..#vd#daag#dv#..
..#mmddttddmm#..
..#ckadggdakc#..
..#atnnddnnat#..
..#gaadggdaag#..
..#fsddyyddsf#..
..#rsbdttdbsr#..
...##dbddbd##...
...#bddbbddb#...
..#bndududbnn#..
..#nnnnnnnnnn#..
....#mw##wm#....
....#cc##cc#....
....####.###...."""),
)

CARPENTER = (
    dict(k='3f2930', c='55332a', m='784632', h='af6841',
         g='943326', a='dc5933', t='ff9b4a', v='ffdc94',
         n='342e40', b='4d4051', d='705764', u='b48a78', w='c8792c'),
    ("""
....###...##....
...#mhm###mm#...
.##chhmmmmhmc##.
.#mmmmmccmmmcc#.
#chmcmmcmcccmck#
#mmccmmckmmcckk#
.kcccmcksckmkc#.
#ckkckssffskkkc#
.#kkssffffffsk#.
.#skfeffffefsk#.
.#rsfeffffefsr#.
..#srrffffrrs#..
..#kssffffssk#..
...##cssssc##...""", """
....##...###....
...#mm###mmm#...
.##mhmmmmhhmc##.
.#mhmmcccmmmmm#.
#chmccmmmcccmcc#
.kmcmcccmmckcmk#
#ccmccmcckkcmk#.
#ckccckkcksskk#.
.#kkcsskcfffsk#.
.#kkcrskcffef#..
#ckkkssckffef#..
.#ckkkksffrrfs#.
..#kkkcssfffsk#.
....##kcssssk#..""", """
....###..###....
...#mmc##mmm#...
.##mhhmmmmmmc##.
.#mmmmmcmccmmc#.
#cmcmccmcmhmcmc#
#ccmccmmccmccck#
.kckmmccmcckcc#.
#ccckccckccckck#
.#kckcckmcckck#.
.#kkckkcckkckk#.
#ckkckckkkckkkc#
.#ckkkkckkkkkk#.
..#ckkkkckkkk#..
....##ssss##...."""),
    ("""
...#gttvvttg#...
.##tagayggata##.
.#taagtaagtaag#.
.#gagagyygagag#.
.#vvvggaaggvvv#.
..#fsckyykcsf#..
..#rswwkkdwsr#..
...##ddbbud##...
...#ddbnnbdd#...
...#dbb##bbd#...
...#ubb##bbu#...
...#wc#..#cw#...
..#wcc#..#ccw#..
..#####..#####..""", """
....##taagt#....
...#gttaagta#...
...#gaaagagg#...
...#gaga#gtg#...
...#tvvv#gag#...
....#sff#ccy#...
....#sff#wwk#...
....#rss#dbb#...
.....###ddbb#...
.....#dddbbb#...
.....#ubbbbu#...
.....#wcmmcw#...
.....#cckkcmc#..
.....########...""", """
...#gtaaaatg#...
.##tagggggata##.
.#taagtaataaag#.
.#gagagaagagag#.
.#vvvggggggvvv#.
..#fswckkkwsf#..
..#rsuwywwwsr#..
...##udbbdd##...
...#ddbnnbdd#...
...#dbb##bbd#...
...#ubb##bbu#...
...#wc#..#cw#...
...#cc#..#cc#...
...####..####..."""),
)

FISHER = (
    dict(k='232338', c='32394e', m='475773', h='8095ae',
         g='245765', a='268788', t='56c3b4', v='ec6342',
         n='805035', b='b17843', d='e4a954', u='ffdc81', w='a45735'),
    ("""
....########....
...#duuuuddd#...
..#duuddudddb#..
..#ddddddddbb#..
..#gggtgaavvg#..
.#buuddddddddb#.
#bdddduudddddbb#
#nnnbbbbbbbnnnn#
.#ckksffffffsk#.
.#skfeffffefsk#.
.#rsfeffffefsr#.
..#crrffffrrc#..
...#ksffffsk#...
....##ssss##....""","""
....########....
...#duuuuddd#...
..#duuddudddb#..
.#dddddddddvb#..
.#gggaaaavvag#..
.#buudddddddbb#.
#bdddduuddddddb#
#nnnbbbdbbnnnnn#
.#kcmccksfffsk#.
.#ckmssksffef#..
..#kcrskfffef#..
..#kkkksffrrfs#.
...#kkcssfffs#..
....##ksssss#...""","""
....########....
...#duuuuddd#...
..#duuddudddb#..
..#ddddddddbb#..
..#gvvaagtggg#..
.#buuddddddddb#.
#bdddduudddddbb#
#nnnbbbbbbbnnnn#
.#kcmckmmcccmk#.
.#ckkcckckcckc#.
..#kckkckckck#..
..#cckkkckkkc#..
...#kckkkkck#...
....##ssss##...."""),
    ("""
..##tguuuugt##..
..#taagppgaag#..
..#aagapyaagg#..
..#ggatppagtg#..
..#ttagppgtat#..
..#fsaybbyasf#..
..#rsgddddgsr#..
...##udbbdu##...
....#ddnndd#....
....#dbnnbd#....
....#gg##gg#....
....#ac##ca#....
...#mcc##ccm#...
...#####.####...""","""
....##gtaat##...
...#gtttgaagu#..
...#gaaagagyp#..
...#gaaa#gapp#..
...#gttt#gtag#..
....#sff#byag#..
....#sff#ddbg#..
....#rss#udbb#..
.....###dddb#...
......#ddddb#...
......#ggggg#...
......#acctg#...
......#cckkgc#..
......#######...""","""
..##tggggggt##..
..#taattttaag#..
..#aadgggdaag#..
..#ggadgdagtg#..
..#ttagyaagat#..
..#fsagbbgasf#..
..#rsgddddgsr#..
...##udbbdu##...
....#ddnndd#....
....#dbnnbd#....
....#gg##gg#....
....#ac##ca#....
....#cc##cc#....
....####.###...."""),
)

ELDER = (
    dict(k='75606a', c='a68c8a', m='d8beab', h='ffedcd',
         g='703e56', a='b45663', t='ed9076', v='ffce81',
         n='3f354b', b='624665', d='856187', u='ba8b9c', w='945447'),
    ("""
......####......
.....#hmmc#.....
.....#mmcc#.....
....##aggg##....
...#hhmmcmmm#...
..#hhmccmhmmc#..
.#hmmcmhmccmmc#.
.#mccmmssmmcmc#.
.#mcmssffsscmc#.
.#ckfeffffefkc#.
.#mkfeffffefkm#.
..#crrffssrrc#..
...#ssffffss#...
....##ssss##....""","""
...####.........
..#hmmc#........
..#mmcc####.....
...#agghhmm##...
..#mmhhmmmmmc#..
.#hmhmmccmhmm#..
.#mmccmhmccmmc#.
.#mccmmcmksscm#.
.#mcmchmsfffsk#.
.#cmcssksffef#..
..#mcrskfffef#..
..#ckkksffrrfs#.
...#kkcssfffs#..
....##csssss#...""","""
......####......
.....#hmmc#.....
....#hhmmcc#....
....#mmcmcc#....
...#cmcckccm#...
..#hhaggggmmc#..
.#hmmcmmhmccmc#.
.#mccmhmmmcmmc#.
.#mmmhmmccmmcc#.
.#cmcmcmckccmc#.
.#mccmcmmckcmc#.
..#ckcckkkckc#..
...#kkkkkkkk#...
....##ssss##...."""),
    ("""
..##ttaaaatt##..
.#tagttvvttgat#.
.#taagtvvtaaat#.
.#aagaayyaagag#.
..#uugudduguu#..
..#fsuddddusf#..
..#rsddbbddsr#..
...##dbuubd##...
..#ubdbddbdbu#..
..#bbddbbddbb#..
..#nnnnnnnnnn#..
....#wn##nw#....
....#kn##nk#....
....####.###....""","""
....##ttaat#....
...#gttaaaaa#...
...#taaaaggt#...
...#gaaaggyv#...
....#uub#dub#...
....#sff#bdub#..
....#sff#dddb#..
....#rss#dbbb#..
....####dbbdb#..
....#ubbddbbbu#.
....#nnnnnnnnn#.
......#wwnnn#...
......#nknnnk#..
......#######...""","""
..##ttaaaatt##..
.#tagttttttgat#.
.#taaataataaat#.
.#aagaattaagag#.
..#uugattaguu#..
..#fsudggdusf#..
..#rsddbbddsr#..
...##dbuubd##...
..#ubdbddbdbu#..
..#bbddbbddbb#..
..#nnnnnnnnnn#..
....#wn##nw#....
....#kn##nk#....
....####.###...."""),
)


def villager(index, direction):
    palette, heads, bodies = (SEED_KEEPER, CARPENTER, FISHER, ELDER)[index]
    view = {'south': 0, 'east': 1, 'north': 2, 'west': 1}[direction]
    return character_grid(direction, heads[view], bodies[view], COLORS | palette)
