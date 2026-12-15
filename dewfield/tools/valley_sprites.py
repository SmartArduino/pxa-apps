# SPDX-License-Identifier: MIT
"""Cell registration for Dewfield's outdoor, mine and inventory atlases."""
from PIL import Image
from goods_pixels import goods

def atlas(source, name):
    with Image.open(source/(name+'.png')) as sheet:
        return sheet.convert('RGBA')

def cells(sheet, columns, rows, specs):
    width=len(columns)-1
    for index,(key,dimensions) in enumerate(specs):
        if not dimensions:
            continue
        row,column=divmod(index,width)
        cell=sheet.crop((columns[column],rows[row],columns[column+1],rows[row+1]))
        mask=cell.getchannel('A').point(lambda alpha: 255 if alpha>=190 else 0)
        bounds=mask.getbbox()
        assert bounds,key
        cell=cell.crop(bounds)
        for suffix,size in dimensions:
            sampled=cell.resize((size[0]*3,size[1]*3),Image.Resampling.BOX)
            yield key+suffix,sampled.resize(size,Image.Resampling.NEAREST)

def singles(names,sizes):
    assert len(names.split())==len(sizes)
    return [(key,[('',size)]) for key,size in zip(names.split(),sizes)]

def valley_sprites(source):
    # Keep the twelve source cell positions stable. Small items use the
    # native inventory grid, including the harvestable cave plants.
    ore=singles('vein_coal vein_copper vein_iron vein_gold vein_amethyst',
                [(22,19)]*5)
    ore += [(None,[])]*3
    ore += singles('cave_gate descend ascend brazier',
                   [(51,44),(20,16),(20,22),(13,21)])
    yield from cells(atlas(source,'cavern'),[0,322,628,940,1261],[0,308,602,920],ore)
    yield from goods()
    props=singles('tulips hedge violets fruit_basket hay_bales scarecrow barrels hive fallen moss fern toadstools boat lotus rushes shoal',
                  [(21,14),(26,18),(20,17),(19,16),(26,23),(24,27),(23,21),(20,22),
                   (31,23),(25,19),(16,13),(15,14),(43,38),(22,14),(17,17),(23,15)])
    yield from cells(atlas(source,'hamlet'),[0,317,627,937,1254],[0,309,652,932,1254],props)
    trees=singles('grove_willow grove_fir grove_oak grove_birch grove_blossom grove_poplar grove_maple grove_snow grove_bare',
                  [(54,56),(39,59),(56,56),(43,58),(49,48),(28,57),(52,55),(44,58),(53,54)])
    grove=atlas(source,'grove')
    for index,(name,dimensions) in enumerate(trees):
        row,column=divmod(index,3)
        limits=([0,434,781,1254],[0,391,866,1254],[0,420,789,1254])[row]
        bands=((0,407),(412,811),(817,1254))[row]
        yield from cells(grove,limits[column:column+2],bands,[(name,dimensions)])
    critters=[]
    for species,poses in [
            ('slime',[(17,13),(19,8),(13,17),(19,11)]),
            ('bat',[(23,16),(25,13),(18,16),(20,14)]),
            ('crab',[(21,17),(21,17),(21,17),(24,18)]),
            ('warden',[(29,27),(29,27),(29,29),(32,23)])]:
        for pose,size in enumerate(poses):
            critters.append((species+str(pose),[('',size)]))
    yield from cells(atlas(source,'critters'),[0,317,628,927,1261],[0,323,609,902,1247],critters)
