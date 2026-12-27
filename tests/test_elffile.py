"""The stub library written without a compiler loads, and its symbols read back."""

import platform
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tools.sos_linux import elffile

NAMES = ["0-JKIdd+Rvk", "7RBSTKGrmDA", "5VlQSzXW-SQ"] + [f"name{index:07d}" for index in range(40)]


class ElfFileTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.library = Path(folder.name) / "stubs.prx"
        elffile.write_stub_library(self.library, "stubs.prx", NAMES)

    def test_symbols_read_back(self):
        self.assertEqual(elffile.symbols(self.library, True), set(NAMES))
        self.assertEqual(elffile.symbols(self.library, False), set())
        self.assertEqual(elffile.needed(self.library), [])

    def test_other_files_have_no_symbols(self):
        self.library.write_bytes(b"not an ELF file")
        self.assertEqual(elffile.symbols(self.library, True), set())
        self.assertEqual(elffile.needed(self.library), [])

    @unittest.skipUnless(sys.platform == "linux" and platform.machine() == "x86_64", "loads an x86-64 library")
    def test_every_stub_returns_zero_and_the_first_calls_are_reported(self):
        code = (
            "import ctypes, sys\n"
            "library = ctypes.CDLL(sys.argv[1])\n"
            "for name in sys.argv[2:]:\n"
            "    stub = library[name]\n"
            "    stub.restype = ctypes.c_uint64\n"
            "    assert stub(1, 2, 3) == 0\n"
        )
        result = subprocess.run([sys.executable, "-c", code, str(self.library), *NAMES], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        expected = [f"[sos-stub] unimplemented NID import called: {name}" for name in NAMES[: elffile.REPORT_LIMIT]]
        self.assertEqual(result.stderr.splitlines(), expected)


if __name__ == "__main__":
    unittest.main()
