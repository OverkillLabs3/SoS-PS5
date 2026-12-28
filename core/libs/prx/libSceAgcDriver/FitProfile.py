"""Copies a GCC profile for the compiler that is to read it: FitProfile.py <compiler> <profile folder> <new folder>

GCC takes a .gcda file only if the version in it is its own, down to the minor one: 15.2 ignores a profile of 15.3
and only prints a warning. The format stays the same within a major version, so the copy gets the compiler's
version. Every function in it has a checksum too, so one that was compiled differently is left out by GCC itself.
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile

MAGIC = b"adcg"  # "gcda", little endian


def compiler_version(compiler):
    """The four bytes this compiler writes into its files, for example *35B for 15.3."""
    with tempfile.TemporaryDirectory() as folder:
        source = pathlib.Path(folder, "empty.cpp")
        source.write_text("int main() { return 0; }\n")
        subprocess.run([compiler, "-ftest-coverage", "-c", source.name, "-o", "empty.o"], cwd=folder, check=True)
        return pathlib.Path(folder, "empty.gcno").read_bytes()[4:8]


def readable(version):
    text = version[::-1].decode("ascii", "replace")  # B53*: B is 1x, then 5, then 3
    return f"{ord(text[0]) - ord('A')}{text[1]}.{text[2]}"


def main():
    compiler, source, target = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    own = compiler_version(compiler)
    files = sorted(source.glob("*.gcda"))
    if not files:
        sys.exit(f"No profile in {source}")
    shutil.rmtree(target, ignore_errors=True)
    target.mkdir(parents=True)
    recorded = set()
    for file in files:
        data = file.read_bytes()
        if data[:4] != MAGIC or data[6:8] != own[2:4]:
            sys.exit(f"{file} was not written by this major version of GCC")
        recorded.add(data[4:8])
        (target / file.name).write_bytes(data[:4] + own + data[8:])
    versions = ", ".join(readable(version) for version in sorted(recorded))
    print(f"-- Profile of the graphics engine: {len(files)} files of GCC {versions} for GCC {readable(own)}")


if __name__ == "__main__":
    main()
