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

    def assert_rejected(self, data, diagnostic):
        result = self.inspect(data)
        self.assertEqual(result.returncode, 1, (result.stdout, result.stderr))
        self.assertEqual(result.stdout, "")
        self.assertTrue(result.stderr.startswith(diagnostic), result.stderr)
        self.assertEqual(len(result.stderr.splitlines()), 1, result.stderr)

    def test_normal_and_delay_imports(self):
        result = self.inspect(pe_metadata())
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            result.stdout.splitlines(),
            ['image: windows-cui (x64)', 'import "kernel32.dll"!"ExitProcess"',
             'delay "d3d12_x.dll"!"Example"'],
        )

    def test_rejects_non_pe(self):
        self.assert_rejected(b"not a runnable image", "inspection failed: malformed image:")

    def test_rejects_other_architecture(self):
        self.assert_rejected(
            pe_metadata(machine=0xAA64),
            "inspection failed: unsupported image: machine 0xaa64 is not AMD64",
        )

    def test_rejects_truncated_headers(self):
        data = pe_metadata()
        for header, length in [
            ("DOS", 0x3F),
            ("NT signature", 0x83),
            ("COFF", 0x97),
            ("optional", 0x187),
            ("section", 0x1AF),
        ]:
            with self.subTest(header=header):
                self.assert_rejected(data[:length], "inspection failed: malformed image:")

    def test_rejects_pe32_magic(self):
        self.assert_rejected(
            pe_metadata(machine=0x014C, magic=0x10B),
            "inspection failed: unsupported image: expected PE32+",
        )

    def test_usage_distinct_from_parse_failure(self):
        result = subprocess.run(
            [str(BINARY)], timeout=10, capture_output=True, text=True
        )
        self.assertEqual(result.returncode, 2, (result.stdout, result.stderr))
        self.assertEqual(result.stdout, "")
        self.assertEqual(result.stderr.splitlines(), ["usage: title_imports <x64-pe-file>"])


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 tests/test_larp_imports.py PATH_TO_TITLE_IMPORTS")
    BINARY = Path(sys.argv.pop()).resolve(strict=True)
    unittest.main()
