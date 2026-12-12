"""Regression cases for check_bsp.py. Fixtures contain only the records under test."""
import lzma
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

import check_bsp as bsp


def compressed(data):
    stream = lzma.compress(data, format=lzma.FORMAT_ALONE)
    payload = stream[13:]
    return struct.pack('<4sII', b'LZMA', len(data), len(payload)) + stream[:5] + payload


def fixture(version=20, extra=None):
    # A single texture and one node with two leaf children. No game assets needed.
    leaf = struct.pack('<ihh3h3hHHHHhh', 0, -1, 0, *([0] * 10), -1, 0)
    lumps = {
        bsp.LUMP_TEXDATA: (0, bytes(32)),
        bsp.LUMP_TEXDATA_STRING_TABLE: (0, bytes(4)),
        bsp.LUMP_TEXDATA_STRING_DATA: (0, b'test\0'),
        bsp.LUMP_PLANES: (0, struct.pack('<4fi', 1, 0, 0, 0, 0)),
        bsp.LUMP_NODES: (0, struct.pack('<iii20x', 0, -1, -2)),
        bsp.LUMP_LEAFS: (1, leaf * 2),
        bsp.LUMP_MODELS: (0, bytes(48)),
    }
    lumps.update(extra or {})
    raw = bytearray(1036)
    struct.pack_into('<4si', raw, 0, b'VBSP', version)
    for index, (revision, data) in sorted(lumps.items()):
        raw.extend(bytes(-len(raw) % 4))
        struct.pack_into('<4i', raw, 8 + 16 * index, len(raw), len(data), revision, 0)
        raw.extend(data)
    return raw


class MapChecks(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / 'test.bsp'

    def check(self, data):
        self.path.write_bytes(data)
        checker = bsp.Checker(bsp.Bsp(self.path), False)
        checker.run()
        return checker

    def test_supported_versions(self):
        for version in (19, 20, 21):
            with self.subTest(version=version):
                checker = self.check(fixture(version))
                self.assertEqual(checker.warnings, [])
                self.assertEqual(checker.stats['leafs'], 2)

    def test_header_errors(self):
        for data, reason in [(b'VBSP', 'incomplete header'),
                             (b'XXXX' + fixture()[4:], 'not a VBSP'),
                             (fixture(22), 'unsupported version'),
                             (fixture()[:-1], 'outside the file')]:
            with self.subTest(reason=reason), self.assertRaisesRegex(bsp.MapError, reason):
                self.check(data)

    def test_compressed_texture_names(self):
        data = compressed(b'test\0')
        checker = self.check(fixture(extra={bsp.LUMP_TEXDATA_STRING_DATA: (0, data)}))
        self.assertEqual(checker.b.lump(bsp.LUMP_TEXDATA_STRING_DATA), b'test\0')

    def test_node_children(self):
        for child, reason in [(-3, 'bad child'), (0, 'nodes contain a loop')]:
            node = struct.pack('<iii20x', 0, -1, child)
            with self.subTest(child=child), self.assertRaisesRegex(bsp.MapError, reason):
                self.check(fixture(extra={bsp.LUMP_NODES: (0, node)}))

    def test_texture_name_reference(self):
        with self.assertRaisesRegex(bsp.MapError, 'bad texture name index'):
            self.check(fixture(extra={bsp.LUMP_TEXDATA_STRING_TABLE: (0, struct.pack('<i', 5))}))

    def test_occluder_without_polygons(self):
        # de_aztec uses area -1 on empty occluders.
        for area in (-1, -2):
            data = struct.pack('<i36xi8x', 1, area)
            raw = fixture(extra={bsp.LUMP_OCCLUSION: (2, data)})
            if area == -1:
                self.assertEqual(self.check(raw).warnings, [])
            else:
                with self.assertRaisesRegex(bsp.MapError, 'bad occluder 0'):
                    self.check(raw)

    def test_cli_optional_data_and_batch_status(self):
        self.path.write_bytes(fixture(extra={bsp.LUMP_OVERLAYS: (0, b'x')}))
        cmd = [sys.executable, bsp.__file__, str(self.path.parent)]
        result = subprocess.run(cmd, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('OK with warnings', result.stdout)
        self.path.with_name('broken.bsp').write_bytes(b'VBSP')
        result = subprocess.run(cmd, capture_output=True, text=True)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn('2 maps checked, 1 with errors', result.stdout)


if __name__ == '__main__':
    unittest.main()
