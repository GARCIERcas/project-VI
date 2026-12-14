"""CLI tests using synthetic PE metadata only. Never executes a fixture."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


def pe_metadata(machine=0x8664, magic=0x20B):
    """Emit one read-only data section with normal and delay imports, no code."""
    data = bytearray(0x600)
    pe = 0x80
    opt = pe + 24
    section = opt + 0xF0
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, pe)
    data[pe:pe + 4] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", data, pe + 4, machine, 1, 0, 0, 0, 0xF0, 0x0022)
    struct.pack_into("<H", data, opt, magic)
    struct.pack_into("<I", data, opt + 8, 0x400)  # initialized data
    struct.pack_into("<QII", data, opt + 24, 0x140000000, 0x1000, 0x200)
    struct.pack_into("<HH", data, opt + 40, 6, 0)
    struct.pack_into("<HH", data, opt + 48, 6, 0)
    struct.pack_into("<II", data, opt + 56, 0x2000, 0x200)
    struct.pack_into("<H", data, opt + 68, 3)  # console subsystem
    struct.pack_into("<QQQQII", data, opt + 72, 0x100000, 0x1000, 0x100000, 0x1000, 0, 16)
    struct.pack_into("<II", data, opt + 112 + 8, 0x1000, 40)
    struct.pack_into("<II", data, opt + 112 + 13 * 8, 0x1100, 64)
    struct.pack_into("<8sIIIIIIHHI", data, section, b".rdata", 0x400, 0x1000,
                     0x400, 0x200, 0, 0, 0, 0, 0x40000040)

    def put(rva, contents):
        off = rva - 0x1000 + 0x200
        data[off:off + len(contents)] = contents

    put(0x1000, struct.pack("<IIIII", 0x1050, 0, 0, 0x1040, 0x1060))
    put(0x1040, b"kernel32.dll\0")
    put(0x1050, struct.pack("<QQ", 0x1070, 0))
    put(0x1060, struct.pack("<QQ", 0x1070, 0))
    put(0x1070, b"\0\0ExitProcess\0")

    put(0x1100, struct.pack("<IIIIIIII", 1, 0x1140, 0x11A0, 0x1150, 0x1160, 0, 0, 0))
    put(0x1140, b"d3d12_x.dll\0")
    put(0x1150, struct.pack("<QQ", 0x1170, 0))
    put(0x1160, struct.pack("<QQ", 0x1170, 0))
    put(0x1170, b"\0\0Example\0")
    return bytes(data)


class ProbeTests(unittest.TestCase):
    def run_probe(self, *args):
        return subprocess.run([str(BINARY), *map(str, args)], capture_output=True,
                              text=True, errors="replace", timeout=10)

    def check_fixture(self, data, expected, *output):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "fixture with spaces.exe"
            path.write_bytes(data)
            result = self.run_probe(path)
        self.assertEqual(result.returncode, expected, (result.stdout, result.stderr))
        for token in output:
            self.assertIn(token, result.stdout)

    def test_imports(self):
        self.check_fixture(pe_metadata(), 0, "import kernel32.dll!ExitProcess",
                           "delay d3d12_x.dll!Example")

    def test_not_pe(self):
        self.check_fixture(b"not an executable", 1)

    def test_truncated(self):
        self.check_fixture(pe_metadata()[:0x98], 1)

    def test_pe32_magic(self):
        self.check_fixture(pe_metadata(magic=0x10B), 1)

    def test_non_amd64_machine(self):
        self.check_fixture(pe_metadata(machine=0xAA64), 1)

    def test_no_arguments(self):
        result = self.run_probe()
        self.assertEqual(result.returncode, 2, (result.stdout, result.stderr))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 tests/test_probe.py PATH_TO_VI_PROBE")
    BINARY = Path(sys.argv.pop()).resolve(strict=True)
    unittest.main()
