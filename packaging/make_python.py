"""Copies the Python that runs this script into <folder>/python, with only the packages that the solver server and the mesher
need, and their licences into <folder>/licenses. Called by cmake/package.cmake.

    python make_python.py <folder>
"""
from __future__ import annotations

import os
import re
import shutil
import sys
from importlib import metadata
from pathlib import Path

PACKAGES = ["jsonschema", "netgen-mesher"]
# Large or useless parts of the standard library: its tests, the editor, the installer, and Tcl/Tk.
SKIPPED_LIBRARY = {"test", "idlelib", "tkinter", "turtledemo", "ensurepip", "venv", "site-packages", "__pycache__"}
# Of Netgen: examples, its own window, and the reader of a file format that FEMi3D reads itself.
SKIPPED_NETGEN = ("share/", "netgen/include/", "netgen/cmake/", "netgen/gui.py", "netgen/libnggui", "netgen/togl", "netgen/read_")
SKIPPED_DLLS = ("_tkinter", "tcl", "tk", "libtommath", "_test", "python.cat")


def with_requirements(names: list[str]) -> list[metadata.Distribution]:
    """The installed packages and everything they need, without optional extras."""
    found: dict[str, metadata.Distribution] = {}
    waiting = list(names)
    while waiting:
        name = re.sub(r"[-_.]+", "-", waiting.pop()).lower()
        if name in found:
            continue
        found[name] = metadata.distribution(name)
        for requirement in found[name].requires or []:
            marker = requirement.partition(";")[2]
            older = re.search(r"python_version\s*<\s*['\"]3\.(\d+)", marker)
            if "extra" in marker or (older and sys.version_info.minor >= int(older.group(1))):
                continue
            waiting.append(re.match(r"[A-Za-z0-9._-]+", requirement).group(0))
    return list(found.values())


def copy_package(package: metadata.Distribution, python: Path, licenses: Path) -> None:
    site = python / "Lib" / "site-packages"
    source_site = Path(package.locate_file("")).resolve()
    for file in package.files or []:
        source = Path(package.locate_file(file)).resolve()
        if not source.is_file() or "__pycache__" in source.parts or file.suffix == ".lib" or \
                file.as_posix().startswith(SKIPPED_NETGEN):
            continue
        if source.is_relative_to(source_site):
            target = site / source.relative_to(source_site)
        elif source.suffix.lower() == ".dll":           # OCCT of Netgen, in python/bin. Netgen finds it by this relative path
            target = Path(os.path.normpath(site / file))
            if not target.is_relative_to(python):
                raise SystemExit(f"{source} would be copied outside of {python}")
        elif re.match(r"(licen[sc]e|credits)", source.name, re.IGNORECASE):
            target = licenses / package.name / source.name
        else:                                           # examples, headers, command-line programs
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
        if source.is_relative_to(source_site) and re.match(r"(licen[sc]e|copying)", source.name, re.IGNORECASE):
            (licenses / package.name).mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, licenses / package.name / source.name)


def main() -> None:
    folder = Path(sys.argv[1]).resolve()
    base = Path(sys.base_prefix)
    python, licenses = folder / "python", folder / "licenses"
    if python.exists():
        shutil.rmtree(python)
    python.mkdir(parents=True)
    version = f"{sys.version_info.major}{sys.version_info.minor}"
    for name in ("python.exe", "python3.dll", f"python{version}.dll", "vcruntime140.dll", "vcruntime140_1.dll", "LICENSE.txt"):
        shutil.copy2(base / name, python / name)
    shutil.copytree(base / "Lib", python / "Lib",
                    ignore=lambda path, names: [name for name in names if name == "__pycache__" or
                                                (Path(path) == base / "Lib" and (name in SKIPPED_LIBRARY or
                                                 # Packages can put their own files here. Only Python's belong in the zip.
                                                 name.partition(".")[0] not in sys.stdlib_module_names))])
    shutil.copytree(base / "DLLs", python / "DLLs",
                    ignore=lambda _, names: [name for name in names if name.lower().startswith(SKIPPED_DLLS)])
    # With this file Python uses only these folders: no registry, no PYTHONPATH or PYTHONHOME, no packages of the user.
    (python / f"python{version}._pth").write_text("Lib\nDLLs\nLib\\site-packages\n", encoding="utf-8")

    licenses.mkdir(exist_ok=True)
    shutil.copy2(base / "LICENSE.txt", licenses / "Python.txt")
    packages = with_requirements(PACKAGES)
    for package in packages:
        copy_package(package, python, licenses)
    print("Private Python:", sys.version.split()[0], "with", ", ".join(f"{p.name} {p.version}" for p in packages))


if __name__ == "__main__":
    main()
