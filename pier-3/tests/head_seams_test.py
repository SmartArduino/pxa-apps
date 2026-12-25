"""Check both game UV paths after exporting the cast, night and set meshes."""
from collections import defaultdict
from pathlib import Path
from vehicle_mesh_test import polygons


def check_head(source, name):
    rows = source.split(f" {name}UV[][8]={{\n")[1].split("};")[0].splitlines()
    shared = defaultdict(set)
    for face, row in zip(polygons(source, name), rows, strict=True):
        _, points, material, _, fallback, _ = face
        if material != "HEAD":
            continue
        xy = list(map(int, row.strip("{},").split(",")))
        for i, p in enumerate(points):
            fine = tuple(xy[2*i:2*i+2])
            assert all(16 <= q <= 63*16 for q in fine), (name, p, fine)
            shared[p].add((fallback[i], fine))

    # Duplicated vertices for smoothing and material assignment still meet
    # at the same millimetre position. Only the rear wrap can split UVs.
    cuts = {p: samples for p, samples in shared.items() if len(samples) > 1}
    assert len(cuts) == 3, (name, cuts)
    for (x, y, z), samples in cuts.items():
        assert x == 0 and y < 0 and len(samples) == 2, (name, x, y, z, samples)
        assert {(u, s) for (u, v), (s, t) in samples} == {(0, 16), (255, 63*16)}
        assert len({(v, t) for (u, v), (s, t) in samples}) == 1


if __name__ == "__main__":
    generated = Path(__file__).resolve().parents[1] / "generated"
    for filename, names in [
        ("models", ("courier", "clerk", "local", "vendor", "pedestrian", "docker")),
        ("night_models", ("wai", "fung")),
        ("set_models", ("casualty",)),
    ]:
        source = (generated / (filename + ".inc")).read_text()
        for name in names:
            check_head(source, name)
            print(name, "continuous head UVs except for the nape")
