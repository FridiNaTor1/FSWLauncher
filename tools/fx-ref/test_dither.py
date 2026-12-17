"""Check fx-ref capture measurements without a game install or a GPU."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


TOOL = sys.argv.pop(1)
if Path(TOOL).is_file():
    TOOL = Path(TOOL).absolute()
DIMX = ((-4, 2, -3, 3), (0, -2, 1, -1), (-3, 3, -4, 2), (1, -1, 0, -2))


class DitherTest(unittest.TestCase):
    def test_brightness(self):
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frame = Path(directory) / 'colours.ppm'
            # Ten pixels. The 90th percentile excludes the single white pixel.
            frame.write_bytes(b'P6\n10 1\n255\n' + bytes([255] * 3 + [255, 0, 0] * 4 +
                              [0, 0, 255] + [0, 255, 0] * 3 + [64] * 3))
            tiny = Path(directory) / 'black.ppm'
            tiny.write_bytes(b'P6\n1 1\n255\n' + bytes(3))
            highlights = Path(directory) / 'highlights.ppm'
            highlights.write_bytes(b'P6\n4 1\n255\n' + bytes([247, 247, 247, 248, 0, 0,
                                                            0, 250, 0, 255, 255, 255]))
            lines = subprocess.check_output([TOOL, 'brightness', frame, tiny, highlights],
                                            text=True).splitlines()
            self.assertIn('18 54 182 255 any channel at 255 90.000%', lines[0])
            self.assertIn('0 0 0 0 any channel at 255 0.000% at 248-255 0.000%', lines[1])
            self.assertIn('any channel at 255 25.000% at 248-255 75.000%', lines[2])

    def test_brightness_region(self):
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frame = Path(directory) / 'corner.ppm'
            frame.write_bytes(b'P6\n3 3\n255\n' + bytes(v for level in
                              [0, 0, 0, 0, 50, 100, 0, 248, 255] for v in [level] * 3))
            cmd = [TOOL, 'brightness', '--rect']
            output = subprocess.check_output(cmd + ['1', '1', '2', '2', frame, frame], text=True)
            self.assertEqual(output.count('2x2+1+1'), 2)
            self.assertEqual(output.count('50 100 255 255 any channel at 255 25.000% at 248-255 50.000%'), 2)
            for rect in ('0 0 1', '-1 0 1 1', '0 0 0 1', '0 1 3 3', '1 0 3 3', '0 0 2x 2',
                         '2147483647 0 2 2', '0 0 9999999999 1'):
                self.assertEqual(subprocess.run(cmd + rect.split() + [frame], capture_output=True).returncode, 2)

    def test_checker(self):
        # Opposite red and green phases, blue stripes, incomplete last row and column.
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frame = Path(directory) / 'odd.ppm'
            pixels = bytes(v for y in range(5) for x in range(7)
                           for v in (10 + (x + y) % 2, 20 - (x + y) % 2, 255 * (x % 2)))
            frame.write_bytes(b'P6\n7 5\n255\n' + pixels)
            output = subprocess.check_output([TOOL, 'checker', frame], text=True)
            self.assertEqual(list(map(float, output.split()[-3:])), [-1, 1, 0])

    def test_local_checker(self):
        # Opposite phases nearly cancel across the frame. The stronger patch
        # touches both far edges and starts on odd pixel parity.
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frame = Path(directory) / 'patches.ppm'
            pixels = bytearray()
            for y in range(32):
                for x in range(97):
                    amplitude = -1 if x < 64 else 2 if x >= 65 else 0
                    pixels.extend((128, 128, 128 + amplitude * ((x + y) % 2)))
            frame.write_bytes(b'P6\n97 32\n255\n' + pixels)
            output = subprocess.check_output([TOOL, 'checker-local', frame], text=True)
            self.assertIn('32x32+65+0', output)
            self.assertEqual(list(map(float, output.split()[-3:])), [0, 0, -2])

            # The second frame has a different peak. Keep the original coordinates.
            other = Path(directory) / 'other.ppm'
            other.write_bytes(b'P6\n97 32\n255\n' + bytes(
                v for y in range(32) for x in range(97)
                for v in (128 + (9 if x < 64 else 1) * ((x + y) % 2), 128, 128)))
            lines = subprocess.check_output([TOOL, 'checker-pair', frame, other], text=True).splitlines()
            self.assertEqual(lines[0], output.strip())
            self.assertIn('32x32+65+0', lines[1])
            self.assertEqual(list(map(float, lines[1].split()[-3:])), [-1, 0, 0])
            other.write_bytes(b'P6\n96 32\n255\n' + bytes(96 * 32 * 3))
            result = subprocess.run([TOOL, 'checker-pair', frame, other], capture_output=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn(b'dimensions differ', result.stderr)

    def test_checker_change(self):
        # A stationary stronger pattern masks a phase reversal in the far corner.
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frames = [Path(directory) / name for name in ('before.ppm', 'after.ppm')]
            for frame, phase in zip(frames, (-1, 1)):
                pixels = bytearray()
                for y in range(47):
                    for x in range(72):
                        amplitude = 127 if x < 32 else phase * 100 if x >= 40 and y >= 15 else 0
                        pixels.extend((128 + amplitude * (1 - 2 * ((x + y) % 2)), 0, 0))
                frame.write_bytes(b'P6\n72 47\n255\n' + pixels)
            result = subprocess.run([TOOL, 'checker-change', *frames], capture_output=True, text=True, check=True)
            self.assertEqual(result.stderr, '')
            lines = result.stdout.splitlines()
            self.assertEqual([float(line.split()[-3]) for line in lines], [-200, 200])
            for line in lines:
                self.assertIn('32x32+40+15', line)

    def test_patch_alignment(self):
        # Move the lower left patch to the upper right. The contrast report
        # must stay at the original coordinates even when the match is exact.
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frames = [Path(directory) / name for name in ('before.ppm', 'after.ppm')]
            for frame, left, top in zip(frames, (0, 5), (4, 0)):
                pixels = bytearray()
                for y in range(36):
                    for x in range(37):
                        inside = left <= x < left + 32 and top <= y < top + 32
                        red = 254 * ((x + y) % 2) if left == 0 else 127
                        pixels.extend((red, 100, 0) if inside else (0, 0, 0))
                frame.write_bytes(b'P6\n37 36\n255\n' + pixels)
            for command in ('checker-pair', 'checker-change'):
                result = subprocess.run([TOOL, command, *frames], capture_output=True, text=True, check=True)
                self.assertEqual(result.stdout.count('32x32+0+4'), 2)
                self.assertIn('falls to 0.0000 at offset (+5,-4)', result.stderr)
                strict = [TOOL, command, '--require-alignment']
                rejected = subprocess.run([*strict, *frames], capture_output=True, text=True)
                self.assertEqual(rejected.returncode, 1)
                self.assertEqual(rejected.stderr, result.stderr)
                self.assertEqual(rejected.stdout, '')
                accepted = subprocess.check_output([*strict, frames[0], frames[0]], text=True)
                self.assertEqual(len(accepted.splitlines()), 2)

    def test_interior_checker(self):
        # Only one window includes the full pattern. Neither axis is aligned
        # to the previous 16-pixel sampling interval.
        with tempfile.TemporaryDirectory(dir='.') as directory:
            frame = Path(directory) / 'interior.ppm'
            pixels = bytearray()
            for y in range(61):
                for x in range(73):
                    sign = 1 - 2 * ((x + y) % 2) if 23 <= x < 55 and 8 <= y < 40 else 0
                    pixels.extend((128 - sign, 128 + 7 * sign, 128))
            frame.write_bytes(b'P6\n73 61\n255\n' + pixels)
            output = subprocess.check_output([TOOL, 'checker-local', frame], text=True)
            self.assertIn('32x32+23+8', output)
            self.assertEqual(list(map(float, output.split()[-3:])), [-2, 14, 0])

    def test_capture(self):
        # Non-integral scaling with a 115-pixel margin on either side.
        # Each DIMX position sees all eight low-bit values equally often
        # when sampling one pixel per PAL cell in the central 800 columns.
        width, height = 1030, 600
        cells = [(2 * (x - 115) + 1) * 640 // 1600 for x in range(width)]
        ramp = [128 + (x // 4) % 8 for x in cells]
        rows = [b''.join(bytes([(v + row[x % 4]) & 248]) * 3 for x, v in zip(cells, ramp))
                for row in DIMX]
        header = f'P6\n{width} {height}\n255\n'.encode()
        with tempfile.TemporaryDirectory(dir='.') as directory:
            def check(*args, status=0):
                result = subprocess.run([TOOL, *args], cwd=directory, capture_output=True, text=True)
                self.assertEqual(result.returncode, status, result.stdout + result.stderr)
                return result.stdout

            root = Path(directory)
            (root / 'full.ppm').write_bytes(header + b''.join(bytes([v]) * 3 for v in ramp) * height)
            image = bytearray(header)
            for y in range(height):
                image.extend(rows[((2 * y + 1) * 512 // (2 * height)) % 4])
            (root / 'pal.ppm').write_bytes(image)
            self.assertIn('100.000%', check('grid', 'pal.ppm'))
            output = check('pattern', 'full.ppm', 'pal.ppm')
            self.assertEqual([float(line.split()[-1]) for line in output.splitlines()], [0, 1])
            check('remap', 'full.ppm', 'pal.ppm')
            image[-1] ^= 1
            (root / 'pal.ppm').write_bytes(image)
            self.assertIn(': 1 pixels differ', check('remap', 'full.ppm', 'pal.ppm', status=1))
            (root / 'tiny.ppm').write_bytes(b'P6\n1 1\n255\nabc')
            check('pattern', 'tiny.ppm', status=2)
            check('checker', 'tiny.ppm', status=2)
            check('checker-local', 'tiny.ppm', status=2)


if __name__ == '__main__':
    unittest.main()
