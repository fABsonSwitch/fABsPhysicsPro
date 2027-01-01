"""Check the 512-cell kernel and pack upgrade without game files."""
import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import batch_ripples as batch


class RippleRows(unittest.TestCase):
    def test_rows(self):
        visited = []
        for invocation in range(24 * 16):
            layer = invocation * 4 // 512
            for offset in range(4):
                y = invocation * 4 + offset
                self.assertEqual(layer, y // 512)
                visited.append(y)
        self.assertEqual(visited, list(range(3 * 512)))
        for old, new in batch.kernels():
            self.assertIn('ivec3(32,24,1)', new)
            self.assertIn('row=int(gl_GlobalInvocationID.y)*4/N;', new)
            self.assertIn('ivec2(1,4)+ivec2(0,offset)', new)
            self.assertIn('offset<4;', new)
            self.assertEqual(old.split('ivec2 cell=')[1].split(), new.split('ivec2 cell=')[1].split()[:-1])

    def test_archive(self):
        with TemporaryDirectory() as d:
            original, improved, extra = [Path(d) / s for s in ('a.zip','b.zip','c.zip')]
            kernels = list(batch.kernels())
            with ZipFile(original, 'x') as z:
                z.comment = b'FPP-replay1FPP-layered'
                z.writestr('other.csh', 'abc')
                for dim in ('world0', 'world1'):
                    for i, (src, _) in enumerate(kernels):
                        z.writestr(f'{dim}/step{i}.csh', src)
            self.assertEqual(batch.update(original, improved), 10)
            with ZipFile(original) as a, ZipFile(improved) as b:
                self.assertEqual(a.comment, b.comment)
                self.assertEqual(a.namelist(), b.namelist())
                self.assertEqual(b.read('other.csh'), b'abc')
                self.assertIsNone(b.testzip())
            with self.assertRaises(ValueError):
                batch.update(improved, extra)
            with self.assertRaises(FileExistsError):
                batch.update(original, improved)
            with ZipFile(original,'a') as z:
                z.writestr('duplicate.csh', kernels[0][0])
            with self.assertRaises(ValueError):
                batch.update(original, extra)
            self.assertFalse(extra.exists())


if __name__ == '__main__':
    unittest.main()
