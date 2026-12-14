"""Windows D3D12 offscreen acceptance check; does not drive the visible window."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

PASS = "PASS: D3D12 WARP verified every pixel across ten synthetic input frames"
PIXEL_FAILURE = "Compare all synthetic frame pixels failed"
PACKET_FAILURE = "Reject invalid synthetic rectangle packet before D3D12 initialization failed (0x80070057)"
PACKET_TOO_LARGE = "Read G: fixture packet failed (0x800700df)"



def rectangle(left, right, bottom, top):
    return struct.pack("<4s6f", b"VI\x01\x01", left, top, left, bottom, right, bottom)


def run(binary, package, *flags):
    return subprocess.run([str(binary), "--package-test", str(package), *flags],
                          capture_output=True, text=True, errors="replace", timeout=60)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    binary = args.binary.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="vi demo pixels ") as directory:
        root = Path(directory)
        packet = root / "rect.vi"
        # Place the rectangle in columns 4–7, not the built-in columns 2–5.
        shifted = rectangle(0.0, 1.0, -0.5, 0.5)
        packet.write_bytes(shifted)
        positive = run(binary, root, "--expect-shifted")
        if positive.returncode != 0 or PASS not in positive.stdout.splitlines():
            raise SystemExit(f"shifted geometry did not pass: {positive!r}")
        # A valid rectangle in columns 0–3 should fail the shifted expectation.
        packet.write_bytes(rectangle(-1.0, 0.0, -0.5, 0.5))
        negative = run(binary, root, "--expect-shifted")
        if (negative.returncode != 1 or PIXEL_FAILURE not in negative.stderr
                or PASS in negative.stdout):
            raise SystemExit(f"mismatched geometry did not fail its pixel assertion: {negative!r}")
        malformed = (
            ("truncated", shifted[:-1], PACKET_FAILURE),
            ("oversized", shifted + b"\x00", PACKET_TOO_LARGE),
            ("wrong version", shifted[:2] + b"\x02" + shifted[3:], PACKET_FAILURE),
        )
        for label, payload, expected in malformed:
            packet.write_bytes(payload)
            result = run(binary, root, "--expect-shifted")
            if result.returncode != 1 or result.stderr.splitlines() != [expected] or PASS in result.stdout:
                raise SystemExit(f"{label} rectangle was not rejected before D3D12 init: {result!r}")
            print(f"PASS: {label} rectangle rejected before D3D12 initialization.")
    print("PASS: synthetic package geometry controls captured D3D12 pixels.")


if __name__ == "__main__":
    main()
