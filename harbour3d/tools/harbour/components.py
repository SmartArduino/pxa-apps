"""Bake conservative part LODs for low-poly kits without re-indexing UVs or skin weights."""
from collections import defaultdict
from itertools import groupby
from math import sqrt


def runs(indices):
    """Sorted half-open draw intervals into the source array."""
    for _, group in groupby(enumerate(sorted(set(indices))), key=lambda pair: pair[1]-pair[0]):
        batch=[v for _,v in group]
        yield batch[0],batch[-1]+1


def islands(faces):
    """Keep an entire welded shell, including any separate UV islands."""
    owner={}
    parents=list(range(len(faces)))

    def root(v):
        while v != parents[v]:
            parents[v]=parents[parents[v]]
            v=parents[v]
        return v

    for i,face in enumerate(faces):
        for v in face:
            parents[root(i)]=root(owner.setdefault(v,i))
    groups=defaultdict(list)
    for i in range(len(faces)):
        groups[root(i)].append(i)
    return list(groups.values())


def part_lod(points, faces, protected=(), max_span=0.25):
    """Drop only whole small components. Positions and max_span have the same units.

    The fourth point coordinate is its bone. Keep one major shell per bone,
    the protected faces' full shells and all long, thin structural pieces.
    """
    locked=set(protected)
    if not faces or max_span<=0:
        raise ValueError("empty mesh or invalid detail threshold")
    if any(len(face)<3 or any(v<0 or v>=len(points) for v in face) for face in faces):
        raise ValueError("bad face indices")
    shells=islands([tuple(tuple(points[v][:4]) for v in face) for face in faces])
    keep=set()
    largest={}
    for i,shell in enumerate(shells):
        vertices={v for j in shell for v in faces[j]}
        positions=[points[v] for v in vertices]
        spans=[max(d)-min(d) for d in list(zip(*positions))[:3]]
        length=sqrt(sum(x*x for x in spans))
        if length>max_span or locked.intersection(shell):
            keep.add(i)
        for bone in {p[3] for p in positions}:
            if bone not in largest or length>largest[bone][0]:
                largest[bone]=(length,i)
    keep.update(i for _,i in largest.values())
    visible={j for i in keep for j in shells[i]}
    vertices={v for j in visible for v in faces[j]}
    return list(runs(vertices)),list(runs(visible))
