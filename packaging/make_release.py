"""Makes everything that is published for one version, with one command:

    python packaging/make_release.py                  build, test, pack, test the zip, collect the sources
    python packaging/make_release.py --package-only   the same without building and the tests before the zip

Use the Python that FEMi3D is built with, and close the workbench first. The result is in the folder "release":
FEMi3D-<version>-win64.zip, FEMi3D-<version>-sources.zip and SHA256SUMS.txt. The version is that of project() in CMakeLists.txt.
Nothing is uploaded. Any failure stops it, and no file of this version is then left in "release".
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "FEM3D-build"
RELEASE = ROOT / "release"


def version() -> str:
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    return re.search(r"project\(FEMi3D VERSION ([0-9.]+)", text).group(1)


def program(name: str) -> str:
    """Of CMake. Its default folder first: with another CMake, vcpkg would compile all libraries again."""
    usual = Path(os.environ["ProgramFiles"]) / "CMake" / "bin" / f"{name}.exe"
    found = str(usual) if usual.exists() else shutil.which(name)
    if not found:
        sys.exit(f"{name} not found: install CMake")
    return found


def step(title: str, *command: object) -> None:
    print(f"\n=== {title}", flush=True)
    start = time.monotonic()
    code = subprocess.run([str(part) for part in command], cwd=ROOT).returncode
    if code != 0:
        sys.exit(f"\nFAILED: {title} (code {code}). No release was made.")
    print(f"--- done in {time.monotonic() - start:.0f} s", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--package-only", action="store_true", help="use what is in FEM3D-build, built and tested before")
    parser.add_argument("--no-sources", action="store_true", help="only the program, for a trial: do not publish it alone")
    parser.add_argument("--check-tag", metavar="TAG", help="only check that this Git tag is v<version>")
    parser.add_argument("--opengl", type=Path, help="for test_zip.py")
    parser.add_argument("--pictures", type=Path, help="for test_zip.py")
    options = parser.parse_args()
    number = version()
    if options.check_tag:
        if options.check_tag != f"v{number}":
            sys.exit(f"The tag is {options.check_tag}, but CMakeLists.txt has version {number}: the tag must be v{number}")
        print(f"The tag {options.check_tag} matches the version in CMakeLists.txt")
        return

    program_zip, sources_zip = RELEASE / f"FEMi3D-{number}-win64.zip", RELEASE / f"FEMi3D-{number}-sources.zip"
    sums = RELEASE / "SHA256SUMS.txt"
    RELEASE.mkdir(exist_ok=True)
    for old in (program_zip, sources_zip, sums):
        old.unlink(missing_ok=True)

    if not options.package_only:
        step("Create the solution", program("cmake"), "-S", ".", "-B", BUILD, "-G", "Visual Studio 17 2022", "-A", "x64",
             f"-DPython_EXECUTABLE={Path(sys.executable).as_posix()}")
        step("Build", program("cmake"), "--build", BUILD, "--config", "Release", "--parallel")
        step("C++ and GUI tests", program("ctest"), "--test-dir", BUILD, "-C", "Release", "--output-on-failure")
        step("Python tests", sys.executable, "-m", "pytest", "-q", "-p", "no:cacheprovider",
             "ThermalSolver/tests/python", "Meshing/tests")

    made = BUILD / "package" / program_zip.name
    made.unlink(missing_ok=True)
    step("Make the zip", program("cpack"), "--config", BUILD / "CPackConfig.cmake", "-C", "Release", "-B", made.parent)
    if not made.exists():
        sys.exit(f"CPack did not make {made}. Was the solution created with this version?")
    extra = [part for name in ("opengl", "pictures") if (value := getattr(options, name)) for part in (f"--{name}", value)]
    step("Test the zip", sys.executable, ROOT / "packaging/test_zip.py", made, BUILD / "QtGui/Release", *extra)
    if not options.no_sources:
        step("Collect the source code of the libraries", sys.executable, ROOT / "packaging/get_sources.py", sources_zip)
    shutil.copy2(made, program_zip)

    files = [file for file in (program_zip, sources_zip) if file.exists()]
    lines = []
    for file in files:
        with open(file, "rb") as data:
            lines.append(f"{hashlib.file_digest(data, 'sha256').hexdigest()} *{file.name}\n")
    sums.write_text("".join(lines), encoding="ascii", newline="\n")
    print(f"\nRelease {number} is ready in {RELEASE}:")
    for file in files:
        print(f"  {file.name}  {file.stat().st_size / 1e6:.0f} MB")


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    main()
