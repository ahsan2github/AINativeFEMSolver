"""Collects the source code of the LGPL and MPL libraries in the zip, as one file to offer next to it.

    python get_sources.py <output.zip> [--cache <folder with files downloaded before>]

The LGPL asks for this. The versions below must be those in the program's zip: change them together with requirements.txt, vcpkg.json,
Qt and packaging/README.txt. Every download is compared with its SHA-256.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
QT = "https://download.qt.io/archive/qt/6.12/6.12.1/submodules/"
SOURCES = [     # file, address, SHA-256, what it is
    ("qtbase-everywhere-src-6.12.1.tar.xz", QT + "qtbase-everywhere-src-6.12.1.tar.xz",
     "cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53", "Qt DLLs in bin (LGPL 3)"),
    ("qtdeclarative-everywhere-src-6.12.1.tar.xz", QT + "qtdeclarative-everywhere-src-6.12.1.tar.xz",
     "91853e52d7ba958bfd85ea46b5efcf4a3b28b02e7bcd0e7c97a7b797ed6d1ecc", "Qt Quick and QML DLLs in bin (LGPL 3)"),
    ("qtsvg-everywhere-src-6.12.1.tar.xz", QT + "qtsvg-everywhere-src-6.12.1.tar.xz",
     "6a7157a9a0556a129ae6582c7fbe57a0d6c0b83083cfcbd38d5d4a93b30c46e1", "Qt SVG DLLs in bin (LGPL 3)"),
    ("OCCT-V8_0_1.tar.gz", "https://github.com/Open-Cascade-SAS/OCCT/archive/V8_0_1.tar.gz",
     "0d6913eae4bcc09a3653ceced6dda1aec11c35a1513d4c06762c9b002092c68a",
     "Open CASCADE, TK*.dll in bin (LGPL 2.1). Built with the patches and build file in OCCT-vcpkg"),
    ("OCCT-netgen-72076a2e13dd.tar.gz", "https://github.com/NGSolve/OCCT/archive/72076a2e13dd9f1ed248702e9fc2876dccf7f167.tar.gz",
     "70b5b0b922351c35ace943f5f3e749a0e32892e2232c065fe167b52672771f3d",
     "Open CASCADE as changed for Netgen, TK*.dll in python\\bin (LGPL 2.1); package netgen-occt 8.0.1.2"),
    ("netgen-d2bf6b4bba5b.tar.gz", "https://github.com/NGSolve/netgen/archive/d2bf6b4bba5b1bf69812c69cc7c124f1e13d1c9e.tar.gz",
     "8d711d36d6884f22d35b66c2954fabbe4adde9b71215d7cadcc744b2ef74f5d9",
     "Netgen, python\\Lib\\site-packages\\netgen and pyngcore (LGPL 2.1); package netgen-mesher 6.2.2608.post150.dev0"),
    ("eigen-3.4.0.tar.gz", "https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz",
     "8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72", "Eigen, compiled into pyfem3d (MPL 2.0)"),
]
# vcpkg's recipe and patches for OCCT; vcpkg keeps them here after a build. The name is in its vcpkg.spdx.json.
OCCT_PORT = "b05bed318d28f193afd7aa3f6f1ef558ff1d7925"
INTRO = """Source code of libraries in FEMi3D
=================================

These are the unchanged source files of the libraries under the GNU LGPL and the MPL that the program uses, in the versions it
contains. Each archive has the licence and the build instructions of its library.

"""


def check_versions() -> None:
    requirements = (ROOT / "requirements.txt").read_text(encoding="utf-8")
    for pin in ("netgen-mesher==6.2.2608.post150.dev0", "netgen-occt==8.0.1.2"):
        if pin not in requirements:
            sys.exit(f"requirements.txt no longer has {pin}: update SOURCES in this file first")
    cache = (ROOT / "FEM3D-build/CMakeCache.txt").read_text(encoding="utf-8")
    installed = Path(re.search(r"^VCPKG_INSTALLED_DIR:\w+=(.+)$", cache, re.MULTILINE).group(1))
    spdx = installed / "x64-windows-fem3d/share/opencascade/vcpkg.spdx.json"
    if OCCT_PORT not in spdx.read_text(encoding="utf-8"):
        sys.exit("vcpkg built another version of OCCT: update SOURCES and OCCT_PORT in this file first")


def fetch(name: str, url: str, sha256: str, cache: Path) -> Path:
    file = cache / name
    if not file.exists():
        print("Downloading", url, flush=True)
        with urllib.request.urlopen(url) as answer, open(file, "wb") as out:
            shutil.copyfileobj(answer, out)
    with open(file, "rb") as data:
        found = hashlib.file_digest(data, "sha256").hexdigest()
    if found != sha256:
        sys.exit(f"{file} is not the expected file: SHA-256 {found}")
    return file


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--cache", type=Path)
    options = parser.parse_args()
    check_versions()
    port = Path(os.environ["LOCALAPPDATA"]) / "vcpkg/registries/git-trees" / OCCT_PORT
    if not (port / "portfile.cmake").exists():
        sys.exit(f"vcpkg's recipe for OCCT is not in {port}: build FEMi3D on this computer first")
    with tempfile.TemporaryDirectory() as folder:
        cache = options.cache or Path(folder)
        files = [(fetch(name, url, sha, cache), url, sha, text) for name, url, sha, text in SOURCES]
        text = INTRO + "\n".join(f"{file.name}\n  {text}\n  from {url}\n  SHA-256 {sha}\n" for file, url, sha, text in files)
        options.output.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(options.output, "w", zipfile.ZIP_STORED) as archive:       # the files are compressed already
            archive.writestr("README.txt", text)
            for file, *_ in files:
                archive.write(file, file.name)
            for file in sorted(port.iterdir()):
                archive.write(file, f"OCCT-vcpkg/{file.name}")
    print(f"{options.output}: {len(files)} archives, all checked, {options.output.stat().st_size / 1e6:.0f} MB")


if __name__ == "__main__":
    main()
