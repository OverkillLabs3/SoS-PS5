import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "core/libs/prx/libSceAgcDriver/FitProfile.py"
TEMPORARY = ROOT / ".tmp-tests"
PROFILE = b"adcg" + b"*35B" + bytes(range(256))


@unittest.skipIf(os.name == "nt", "the profile is for Linux builds, and the compiler here is a shell script")
class FitProfile(unittest.TestCase):
    """The compiler here is a script that writes the start of a .gcno file as GCC does."""

    def run_with(self, version, data=PROFILE):
        TEMPORARY.mkdir(exist_ok=True)
        folder = tempfile.TemporaryDirectory(dir=TEMPORARY)
        self.addCleanup(folder.cleanup)
        base = Path(folder.name)
        compiler = base / "g++"
        compiler.write_text(f"#!/bin/sh\nprintf 'oncg{version}rest' > empty.gcno\n")
        compiler.chmod(0o755)
        source = base / "with a space"
        source.mkdir()
        if data is not None:
            (source / "core#a.cpp.gcda").write_bytes(data)
        self.target = base / "fitted"
        self.target.mkdir()
        (self.target / "old.gcda").write_bytes(b"left over")
        return subprocess.run([sys.executable, SCRIPT, compiler, source, self.target], capture_output=True, text=True)

    def test_another_minor_version(self):
        result = self.run_with("*25B")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("GCC 15.3 for GCC 15.2", result.stdout)
        self.assertEqual([file.name for file in self.target.iterdir()], ["core#a.cpp.gcda"])
        self.assertEqual((self.target / "core#a.cpp.gcda").read_bytes(), b"adcg*25B" + PROFILE[8:])

    def test_the_same_version(self):
        self.assertEqual(self.run_with("*35B").returncode, 0)
        self.assertEqual((self.target / "core#a.cpp.gcda").read_bytes(), PROFILE)

    def test_what_does_not_fit_is_an_error(self):
        self.assertNotEqual(self.run_with("*26B").returncode, 0)  # GCC 16.2
        self.assertNotEqual(self.run_with("*35B", b"something else").returncode, 0)
        self.assertNotEqual(self.run_with("*35B", None).returncode, 0)


if __name__ == "__main__":
    unittest.main()
