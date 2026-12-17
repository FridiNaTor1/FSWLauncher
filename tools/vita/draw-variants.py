#!/usr/bin/env python3
"""Write the specialised draw programs dv_<D><T><F><S>.fp from draw.fp.in.

D discard 0/1, T texture function n (none) m d h c, F fog 0/1, S sampling
0/1/2 (see the template). Untextured programs only have S 0. The half
precision set dv_<D><T><F>0h.fp: sampling 0, functions n m d h. The short
programs fv_<D><T><F><S>.fp from fast.fp.in: functions n m d h, S 0 (direct
read) / 1 / 2 (mesh LOD) / 3 (dependent read; untextured: 0 only). Run from the project root after
editing a template, then tools/vita/compile-shaders.sh. The merged lightmap
programs lm_<F><S><L>.fp from lmerge.fp.in (fog, base and lightmap sampling).
"""
import pathlib

root = pathlib.Path(__file__).resolve().parents[2] / "engine/platform/gxm"
template = (root / "draw.fp.in").read_text()
fast = (root / "fast.fp.in").read_text()
lmerge = (root / "lmerge.fp.in").read_text()
functions = {"n": -1, "m": 0, "d": 1, "h": 2, "c": 3}


def names():
    for d in (0, 1):
        for t, value in functions.items():
            for f in (0, 1):
                for s in ((0,) if value < 0 else (0, 1, 2)):
                    yield f"dv_{d}{t}{f}{s}", d, value, f, s, 0
    for d in (0, 1):
        for t, value in functions.items():
            if t == "c":
                continue
            for f in (0, 1):
                yield f"dv_{d}{t}{f}0h", d, value, f, 0, 1


def fast_names():
    for d in (0, 1):
        for t, value in functions.items():
            if t == "c":
                continue
            for f in (0, 1):
                for s in ((0,) if value < 0 else (0, 1, 2, 3)):
                    yield f"fv_{d}{t}{f}{s}", d, value, f, s


if __name__ == "__main__":
    for old in [*root.glob("dv_*.fp"), *root.glob("fv_*.fp"), *root.glob("lm_*.fp")]:
        old.unlink()
    for name, d, t, f, s, h in names():
        header = f"#define DISCARD {d}\n#define TEXFN {t}\n#define FOG {f}\n#define SAMPLE {s}\n#define HALF {h}\n"
        (root / f"{name}.fp").write_text(header + template)
    for name, d, t, f, s in fast_names():
        header = f"#define DISCARD {d}\n#define TEXFN {t}\n#define FOG {f}\n#define SAMPLE {s}\n"
        (root / f"{name}.fp").write_text(header + fast)
    for f in (0, 1):
        for s in (0, 1, 2, 3):
            for l in (0, 1, 2, 3):
                header = f"#define FOG {f}\n#define SAMPLE {s}\n#define LSAMPLE {l}\n"
                (root / f"lm_{f}{s}{l}.fp").write_text(header + lmerge)
