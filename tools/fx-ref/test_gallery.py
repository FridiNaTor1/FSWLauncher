"""Check the original PC capture requirement using tiny generated PNGs."""
import struct
import tempfile
import unittest
import zlib
from pathlib import Path

from gallery import SCENES, check_pc_references


def pixel(gray):
    def chunk(tag, data):
        return (struct.pack('>I', len(data)) + tag + data
                + struct.pack('>I', zlib.crc32(tag + data)))

    return (b'\x89PNG\r\n\x1a\n'
            + chunk(b'IHDR', struct.pack('>IIBBBBB', 1, 1, 8, 0, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(bytes([0, gray])))
            + chunk(b'IEND', b''))


class ReferenceTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        for i, (scene, (_, pal)) in enumerate(SCENES.items()):
            (self.root / f'{scene}-pcref.png').write_bytes(pixel(i))
            (self.root / f'{pal}-pal.png').write_bytes(pixel(i + 10))

    def test_missing(self):
        (self.root / 'street-pcref.png').unlink()
        with self.assertRaisesRegex(ValueError, 'street-pcref'):
            check_pc_references(self.root)

    def test_duplicates(self):
        native = self.root / 'mixed/pc-1920x1080/training-ours-after.png'
        native.parent.mkdir(parents=True)
        native.write_bytes(pixel(20))
        check_pc_references(self.root)
        for source in (native, self.root / 'chapter-pal.png', self.root / 'menu-pcref.png'):
            with self.subTest(source=source):
                (self.root / 'smoke-pcref.png').write_bytes(source.read_bytes())
                with self.assertRaisesRegex(ValueError, 'duplicates'):
                    check_pc_references(self.root)


if __name__ == '__main__':
    unittest.main()
