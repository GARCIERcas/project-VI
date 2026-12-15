"""Audit PE direct and delay imports for the project's own C/C++ Windows builds.

Run after native builds: python tests/test_native_dependencies.py PATH_TO_TITLE_IMPORTS
The parser inspects metadata; none of the audited PE files is loaded or executed.
"""
from pathlib import Path
import argparse
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
CRT = re.compile(
    r"api-ms-win-crt-(?:convert|environment|filesystem|heap|locale|math|private|runtime|stdio|string)-l1-1-0\.dll"
)
BASE = {"kernel32.dll", "ucrtbase.dll"}
GFX = {"d3d12.dll", "dxgi.dll", "user32.dll", "d3dcompiler_47.dll"}
FIXTURE = {"vi-binding-fixture.dll"}
EXAMPLES = "rust/debug/examples/"
NATIVE = {
    "vi-worker.exe": set(),
    "vi-demo.exe": GFX,
    "test_guest_clock.exe": set(),
    "test_guest_fs.exe": set(),
    "test_guest_rect.exe": set(),
    "test_guest_input.exe": set(),
    "test_lifecycle.exe": set(),
    "vi_lifecycle_fixture.dll": set(),
    EXAMPLES + "vi-binding-consumer.exe": FIXTURE,
    EXAMPLES + "vi-binding-fixture.dll": set(),
}
CROSS = {
    "vi-worker-cross.exe": set(),
    "vi-demo-preflight.exe": GFX,
    "test_guest_clock.exe": set(),
    "test_guest_fs-cross.exe": set(),
    "test_lifecycle.exe": set(),
    "vi_lifecycle_fixture.dll": set(),
    "cross-bind/vi-binding-consumer.exe": FIXTURE,
    "cross-bind/vi-binding-fixture.dll": set(),
    "vi-probe.exe": set(),
}
RECORD = re.compile(r'(import|delay) "([A-Za-z0-9._-]+\.dll)"!.+', re.IGNORECASE)


def audit(parser, image, required):
    result = subprocess.run([str(parser), str(image)], capture_output=True,
                            text=True, errors="replace", timeout=15)
    metadata = result.stdout.splitlines()
    if result.returncode or not metadata or not re.fullmatch(r"image: .* \(x64\)", metadata[0]):
        raise ValueError(f"{image.name}: invalid x64 parser result: {result!r}")
    observed = {"import": set(), "delay": set()}
    for line in metadata[1:]:
        item = RECORD.fullmatch(line)
        if not item:
            raise ValueError(f"{image.name}: unrecognized metadata: {line!r}")
        observed[item[1].lower()].add(item[2].lower())
    unexpected = {
        dll for dll in observed["import"]
        if dll not in required | BASE and not CRT.fullmatch(dll)
    }
    missing = (required | {"kernel32.dll"}) - observed["import"]
    if unexpected or missing or observed["delay"]:
        raise ValueError(
            f"{image.name}: unexpected={sorted(unexpected)} missing={sorted(missing)} "
            f"delay={sorted(observed['delay'])}"
        )
    print(f"PASS: {image.name}: {', '.join(sorted(observed['import']))}; no delay imports")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("parser", type=Path, help="trusted locally built larp-pe title_imports example")
    cli.add_argument("--cross", action="store_true", help="inspect current project's local cross-build set")
    args = cli.parse_args()
    parser = args.parser.resolve(strict=True)
    for name, required in (CROSS if args.cross else NATIVE).items():
        try:
            audit(parser, ROOT / "build" / name, required)
        except (ValueError, OSError, subprocess.TimeoutExpired) as error:
            raise SystemExit(str(error)) from error


if __name__ == "__main__":
    main()
