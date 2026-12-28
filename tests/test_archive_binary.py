"""Check the installed entry point independently of the build directory."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from check_install import check_binary


class BinaryTests(unittest.TestCase):
    def test_metadata(self):
        check_binary(b"MZ\x00ordinary build\x00")
        with self.assertRaisesRegex(ValueError, "native entry"):
            check_binary(b"PK\x00")

    def test_probes(self):
        for encoding in ("ascii", "utf-16le"):
            with self.subTest(encoding=encoding):
                with self.assertRaisesRegex(ValueError, "instrumentation"):
                    check_binary(b"MZ\0" + "QA1234 simulated input".encode(encoding))

    def test_version_and_build_path(self):
        for version in ("0.1.0-dev.221", "1.0.0"):
            data = b"MZ\0" + version.encode() + b"\0"
            check_binary(data, version)
            check_binary(b"MZ\xff\x0f" + version.encode() + b"\0", version)
            with self.assertRaisesRegex(ValueError, "another version"):
                check_binary(data, "0.1.0-dev.22")
            with self.assertRaisesRegex(ValueError, "build path"):
                check_binary(data + rb"C:\Users\Test\symbols.pdb", version)


if __name__ == "__main__":
    unittest.main()
