"""Exercise the vendored Larp parser using only synthetic PE metadata."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from test_probe import pe_metadata


class ImportsTests(unittest.TestCase):
    def inspect(self, data):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "synthetic input.exe"
            path.write_bytes(data)
            return subprocess.run(
                [str(BINARY), str(path)], timeout=10, capture_output=True, text=True
            )

    def test_normal_and_delay_imports(self):
        result = self.inspect(pe_metadata())
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            result.stdout.splitlines(),
            ['image: windows-cui (x64)', 'import "kernel32.dll"!"ExitProcess"',
             'delay "d3d12_x.dll"!"Example"'],
        )

    def test_rejects_non_pe(self):
        result = self.inspect(b"not a runnable image")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")

    def test_rejects_other_architecture(self):
        result = self.inspect(pe_metadata(machine=0xAA64))
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 tests/test_larp_imports.py PATH_TO_TITLE_IMPORTS")
    BINARY = Path(sys.argv.pop()).resolve(strict=True)
    unittest.main()
