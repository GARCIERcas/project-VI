"""Orchestrate the self-owned Windows worker and offscreen D3D12 package checks."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PACKAGE_PASS = "PASS: synthetic package geometry controls captured D3D12 pixels."
WORKER_CASES = (
    ((), "PASS: native x64 self-test exited with the expected status."),
    (("--check-timeout",), "PASS: timed-out self-test terminated."),
    (("--check-start-failure",), "PASS: self-test startup failure was rejected."),
    (("--check-os-refusal",), "PASS: Win32 rejected process creation (87)."),
)


def run(command, timeout):
    return subprocess.run(command, cwd=ROOT, timeout=timeout, capture_output=True,
                          text=True, errors="replace", check=False)


def require(result, code, stdout_line=None, stderr_prefix=None):
    if (result.returncode != code
            or (stdout_line is not None and stdout_line not in result.stdout.splitlines())
            or (stderr_prefix is not None and not result.stderr.startswith(stderr_prefix))
            or (code != 0 and any(line.startswith("PASS:") for line in result.stdout.splitlines()))):
        raise SystemExit(f"Unexpected result: {result!r}")


def main():
    if len(sys.argv) != 1:
        raise SystemExit("usage: python tests/test_worker_demo.py")
    if sys.platform != "win32":
        raise SystemExit("This integrated smoke test requires native Windows.")
    worker = ROOT / "build" / "vi-worker.exe"
    demo = ROOT / "build" / "vi-demo.exe"
    helper = ROOT / "tests" / "test_demo_output.py"
    for path in (worker, demo, helper):
        if not path.is_file() or path.resolve().parent != path.parent:
            raise SystemExit(f"Missing or redirected project build/test file: {path}")
    for flags, diagnostic in WORKER_CASES:
        result = run([str(worker), *flags], 15)
        require(result, 0, stdout_line=diagnostic)
        print(diagnostic)
    require(run([str(worker), "--not-a-vi-option"], 15), 2,
            stderr_prefix="Usage: vi-worker.exe")
    print("PASS: worker rejected an unsupported option.")
    result = run([sys.executable, str(helper), str(demo)], 330)
    require(result, 0, stdout_line=PACKAGE_PASS)
    print(result.stdout, end="")
    print("PASS: Windows worker lifecycle and synthetic D3D12 package checks.")


if __name__ == "__main__":
    main()
