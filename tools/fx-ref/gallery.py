"""Write a local comparison page to stdout. Save it in the evidence root.

Original PC frames belong at <scene>-pcref.png in that root. The pc-* folders
under mixed/ are native runs using the PC install, never reference frames.
"""
import argparse
import filecmp
import struct
from pathlib import Path


SCENES = {
    'training': ('MOUT 1 training ground', 'training'),
    'street': ('Chapter 1 street', 'smoke'),
    'smoke': ('Chapter 1 smoking truck', 'chapter'),
    'menu': ('Options', 'options'),
}


def check_pc_references(root):
    """Reject missing shots and byte-identical copies before final review."""
    refs = [root / f'{scene}-pcref.png' for scene in SCENES]
    missing = [path.name for path in refs if not path.is_file()]
    if missing:
        raise ValueError('Missing original PC captures: ' + ', '.join(missing))

    candidates = [root / f'{pal}-pal.png' for _, pal in SCENES.values()]
    candidates.extend(root.glob('mixed/*/*-ours-*.png'))
    for ref in refs:
        png_size(ref)
        for other in candidates:
            if filecmp.cmp(ref, other, shallow=False):
                raise ValueError(f'{ref.name} duplicates {other.relative_to(root)}')
        candidates.append(ref)


def gallery(root):
    yield """<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Picture comparisons</title>
<style>
body { margin: auto; padding: 1rem; max-width: 1000px; background: #191b1e;
       color: #eee; font: 16px/1.5 system-ui }
a { color: #95d8ff }
section { display: grid; grid-template-columns: repeat(2,minmax(0,1fr)); gap: 1rem }
img { display: block; max-width: 100%; height: auto; margin-top: .5rem }
h2 { border-top: 1px solid #666; padding-top: 1rem }
</style>
<h1 id="top">Picture comparisons</h1>
<p>Open any frame at full size. Each native pair includes a 200% crop.
Reference cameras and Chapter 1 timing may differ. Compare the sky and
smoke edges visually.</p>"""
    yield ' · '.join(f'<a href="#{scene}">{title}</a>'
                     for scene, (title, _) in SCENES.items())
    for scene, (title, pal) in SCENES.items():
        yield f'<h2 id="{scene}">{title}</h2><section>'
        yield frame(root, 'PCSX2 PAL', f'{pal}-pal.png')
        reference = f'{scene}-pcref.png'
        if (root / reference).is_file():
            yield frame(root, 'Original PC', reference)
        else:
            yield f'<div>Original PC capture missing<br><code>{reference}</code></div>'
        yield '</section>'
        for size in ('1440x1080', '1920x1080', '3840x2160'):
            for install, label in (('pal', 'PS2'), ('pc', 'PC')):
                yield f'<h3>Native · {label} data · {size}</h3><section>'
                for mode in ('before', 'after'):
                    base = f'mixed/{install}-{size}/{scene}-ours-{mode}'
                    yield frame(root, mode.title(), base + '.png', base + '-200.png',
                                expected=size)
                yield '</section>'
        yield '<p><a href="#top">Back to scenes</a></p>'


def png_size(path):
    # Reserve layout space before lazy loading. Check both ends so an
    # interrupted capture with a complete header is caught too.
    with path.open('rb') as stream:
        header = stream.read(24)
        if len(header) != 24 or header[:16] != b'\x89PNG\r\n\x1a\n\0\0\0\rIHDR':
            raise ValueError(f'{path} has no PNG header')
        width, height = struct.unpack('>II', header[16:])
        stream.seek(-12, 2)
        if not width or not height or stream.read() != b'\0\0\0\0IEND\xaeB`\x82':
            raise ValueError(f'{path} has invalid dimensions or is incomplete')
        return width, height


def frame(root, label, *paths, expected=None):
    parts = [f'<div>{label}']
    for index, path in enumerate(paths):
        width, height = png_size(root / path)
        if index == 0 and expected and f'{width}x{height}' != expected:
            raise ValueError(f'{path} is {width}x{height}, expected {expected}')
        parts.append(f'<a href="{path}"><img loading="lazy" width="{width}" height="{height}" '
                     f'src="{path}" alt="{path}"></a>')
    return ''.join(parts) + '</div>'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--require-pc', action='store_true',
                        help='require four distinct PC shots and reject exact copies of gallery images')
    args = parser.parse_args()
    try:
        if args.require_pc:
            check_pc_references(args.root)
        print('\n'.join(gallery(args.root)))
    except (OSError, ValueError) as error:
        parser.error(str(error))
