"""Exercise the actual bounded standard-input entry point with inert metadata."""
from pathlib import Path
import struct
import subprocess
import sys
import unittest


def container():
    dxil = struct.pack("<II4sIII4s", 0x50066, 7, b"DXIL", 0x106, 16, 4, b"BC\xc0\xde")
    part = struct.pack("<4sI", b"DXIL", len(dxil)) + dxil
    return struct.pack("<4s16sHHIII", b"DXBC", bytes(16), 1, 0, 36 + len(part), 1, 36) + part


class CliTest(unittest.TestCase):
    def invoke(self, data, *args):
        return subprocess.run([str(EXE), *args], input=data, capture_output=True, timeout=15)

    def test_reads_dxil_from_container(self):
        r = self.invoke(container())
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn(b"Compute", r.stdout)
        self.assertRegex(r.stdout, rb"(6\.6|\(6, 6\))")
        self.assertEqual(r.stderr, b"")

    def test_format_failure_has_no_metadata(self):
        for data in (b"", container()[:-1], container().replace(b"DXIL", b"STAT", 1)):
            with self.subTest(length=len(data)):
                r = self.invoke(data)
                self.assertEqual(r.returncode, 1, r.stderr)
                self.assertEqual(r.stdout, b"")
                self.assertTrue(r.stderr)

    def test_rejects_path_argument(self):
        r = self.invoke(container(), "shader.dxbc")
        self.assertEqual(r.returncode, 2, r.stderr)
        self.assertEqual(r.stdout, b"")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python tests/test_shader_inspect.py INSPECT_CONTAINER")
    EXE = Path(sys.argv.pop(1)).resolve(strict=True)
    unittest.main()
