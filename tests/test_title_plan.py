"""Tests dependency discovery, not loading. Fixtures are inert PE metadata."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import unittest

from test_probe import pe_metadata


class PlanTests(unittest.TestCase):
    def invoke(self, root, entry="title.exe"):
        return subprocess.run(
            [str(BINARY), str(root), entry], timeout=10, capture_output=True, text=True
        )

    def test_recursion_cycle_and_delay(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            data = pe_metadata()
            (folder / "Title.EXE").write_bytes(data)
            # Fake local candidate with imports back to its own basename.
            (folder / "KERNEL32.DLL").write_bytes(data)
            result = self.invoke(folder)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('"title.exe"\tdirect\t"kernel32.dll"\tlocal-candidate\t1', result.stdout)
        self.assertIn('"title.exe"\tdelay\t"d3d12_x.dll"\tneeds-resolver\t1', result.stdout)
        self.assertIn('"kernel32.dll"\tdirect\t"kernel32.dll"\tlocal-candidate\t1', result.stdout)
        self.assertIn("ok: 2 images inspected;", result.stdout)

    def test_never_treats_an_entry_argument_as_a_path(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            for value in ("../title.exe", "/title.exe", "C:title.exe", "NUL.exe"):
                self.assertEqual(self.invoke(root, value).returncode, 1, value)

    def test_present_delay_dependency_is_discovered_without_loading(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / "title.exe").write_bytes(pe_metadata())
            (root / "D3D12_X.DLL").write_bytes(pe_metadata())
            result = self.invoke(root)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('"title.exe"\tdelay\t"d3d12_x.dll"\tlocal-candidate\t1', result.stdout)
        self.assertIn('"d3d12_x.dll"\tdirect\t"kernel32.dll"\tneeds-resolver\t1',
                      result.stdout)
        self.assertIn("ok: 2 images inspected;", result.stdout)

    def test_invalid_candidate_stops_plan(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / "title.exe").write_bytes(pe_metadata())
            (root / "kernel32.dll").write_bytes(b"not PE")
            result = self.invoke(root)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")

    @unittest.skipUnless(os.name == "posix", "uses Linux symlink fixtures")
    def test_package_file_symlink_is_not_followed(self):
        with tempfile.TemporaryDirectory() as work:
            top = Path(work)
            root = top / "package"
            root.mkdir()
            outside = top / "other.dll"
            outside.write_bytes(pe_metadata())
            (root / "title.exe").write_bytes(pe_metadata())
            (root / "kernel32.dll").symlink_to(outside)
            result = self.invoke(root)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 tests/test_title_plan.py PATH_TO_TITLE_PLAN")
    BINARY = Path(sys.argv.pop()).resolve(strict=True)
    unittest.main()
