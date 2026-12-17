#!/usr/bin/env python3
"""Write the specialised mesh vertex programs mv_<K><S><L><F>.vp from mesh.vp.in.

K kind 0 lit, 1 dual, 2 lightmap, 3 shadow volume; S skinning 0/1; L lights
0 (every object unlit; kinds 0 / 1 only), 1 no point lights, 2 point lights;
F fog 0/1 (see the template). The merged lightmap programs ml_<S><L><F>.vp
(kind 2, MERGED 1). Run from the project root after editing the
template, then tools/vita/compile-shaders.sh. cmake/vita_shaders.cmake and
gxm_renderer.cpp (MeshKey) use the same set.
"""
import pathlib

root = pathlib.Path(__file__).resolve().parents[2] / "engine/platform/gxm"
template = (root / "mesh.vp.in").read_text()


def names():
    for k in range(4):
        for s in ((0,) if k == 3 else (0, 1)):
            for l in ((1,) if k == 3 else (1, 2) if k == 2 else (0, 1, 2)):
                for f in ((0,) if k == 3 else (0, 1)):
                    yield f"mv_{k}{s}{l}{f}", k, s, l, f, 0
    for s in (0, 1):
        for l in (1, 2):
            for f in (0, 1):
                yield f"ml_{s}{l}{f}", 2, s, l, f, 1


if __name__ == "__main__":
    for old in [*root.glob("mv_*.vp"), *root.glob("ml_*.vp")]:
        old.unlink()
    for name, k, s, l, f, merged in names():
        header = f"#define KIND {k}\n#define SKIN {s}\n#define LIGHT {l}\n#define FOG {f}\n#define MERGED {merged}\n"
        (root / f"{name}.vp").write_text(header + template)
