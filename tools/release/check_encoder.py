#!/usr/bin/env python3
"""Check an AppImage or a portable zip, including the standalone encoder and its source."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
from zipfile import ZipFile


def check_files(program, docs):
    for path in (program, docs / 'licenses/ffmpeg-x264/GPL-2.0.txt', docs / 'licenses/ffmpeg-x264/README.md',
                 docs / 'source/build_encoder.sh', docs / 'source/ffmpeg-7.1.1.tar.xz',
                 docs / 'source/x264-31e19f92f00c7003fa115047ce50978bc98c3a0d.tar.gz'):
        if not path.is_file() or not path.stat().st_size:
            raise SystemExit(f'Package is missing {path}')


def check_decode(folder):
    data = (folder / 'Vita encoder test.avc').read_bytes()
    video = folder / 'Vita encoder test.h264'
    sizes = struct.unpack('<63I', data[28:])
    probe = subprocess.run(['ffprobe', '-v', 'error', '-show_frames', '-show_streams', '-of', 'json', str(video)],
                           capture_output=True, text=True, check=True)
    if probe.stderr:
        raise SystemExit(probe.stderr)
    result = json.loads(probe.stdout)
    stream = result['streams'][0]
    if (stream['profile'] != 'Constrained Baseline' or stream['has_b_frames'] or stream['refs'] > 3
            or stream['level'] > 30 or stream['pix_fmt'] != 'yuv420p'):
        raise SystemExit(f'Unsupported Vita video stream: {stream}')
    frames = result['frames']
    if len(frames) != len(sizes) or sum(sizes) != video.stat().st_size:
        raise SystemExit('Video length or frame count differs from the index')
    for i, (frame, size) in enumerate(zip(frames, sizes)):
        if ((frame['width'], frame['height']) != (640, 480) or int(frame['pkt_size']) != size
                or frame['key_frame'] != int(i % 60 == 0)):
            raise SystemExit(f'Unexpected decoded frame {i}: {frame}')
    print('Decoded 63 frames, all sizes and keyframes match the Vita index.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('package', type=Path)
    parser.add_argument('test', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        runner = []
        if args.package.suffix == '.zip':
            with ZipFile(args.package) as archive:
                archive.extractall(folder)
            folder /= 'FSWLauncher-Windows-x64'
            check_files(folder / 'ffmpeg.exe', folder)
            wine = shutil.which('wine64') or shutil.which('wine')
            if not wine:
                print('Windows package contents verified. Wine unavailable, see Linux for the encode test.')
                return
            runner = [wine]
        else:
            subprocess.run([args.package.resolve(), '--appimage-extract'], cwd=folder, check=True,
                           stdout=subprocess.DEVNULL)
            usr = folder / 'squashfs-root/usr'
            check_files(usr / 'bin/ffmpeg', usr / 'share/doc/fsw-launcher')
            folder = usr / 'bin'
        test = shutil.copy2(args.test, folder / args.test.name)
        subprocess.run([*runner, test], cwd=folder, check=True, timeout=90)
        check_decode(folder)


if __name__ == '__main__':
    main()
