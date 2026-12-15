"""A self-owned child with a negative signed Windows status must stop the batch."""
from pathlib import Path
from shutil import copy2, copytree
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
STATUS = 0x80000000


def main():
    if sys.platform != "win32" or len(sys.argv) != 1:
        raise SystemExit("Run this integration test in the Windows MSVC command prompt.")
    with tempfile.TemporaryDirectory(prefix="vi-exit-") as directory:
        fixture = Path(directory)
        for name in ("build-runtime-tests.cmd", "build-worker.cmd"):
            copy2(ROOT / name, fixture)
        copytree(ROOT / "src", fixture / "src")
        (fixture / "tests").mkdir()
        for name in ("test_guest_rect.cpp", "test_guest_input.cpp"):
            copy2(ROOT / "tests" / name, fixture / "tests")
        (fixture / "tests" / "test_guest_fs.cpp").write_text(
            "#include <windows.h>\nint main() { ExitProcess(0x80000000u); }\n",
            encoding="ascii",
        )
        result = subprocess.run(
            ["cmd.exe", "/d", "/c", "build-runtime-tests.cmd"],
            cwd=fixture, capture_output=True, text=True, errors="replace", timeout=120,
        )
        lines = result.stdout.splitlines()
        if (result.returncode & 0xFFFFFFFF != STATUS
                or "[test] read-only guest filesystem" not in lines
                or any(line.startswith("[test]") and line != "[test] read-only guest filesystem"
                       for line in lines)):
            raise SystemExit(f"Runtime batch masked the child status: {result!r}")
    print("PASS: negative signed worker status stops the runtime batch.")


if __name__ == "__main__":
    main()
