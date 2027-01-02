"""Tests the zip made by cmake/package.cmake as on a computer without Qt, Python or Visual Studio.

    python test_zip.py <zip> <folder with tst_workbench.exe> [--opengl <dll>] [--pictures <folder>]

Unpacks the zip into a temporary folder and runs the workbench, an analysis and the window tests there, with a nearly empty
environment. Every DLL they load must come from the zip or be a part of Windows, and the C++ runtime must come from the zip.
--opengl: a software OpenGL, for a computer without a graphics card.
"""
from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

WORKBENCH_SECONDS = 20
TEST_SECONDS = 300
RUNTIME = re.compile(r"(msvcp|vcruntime|concrt)140", re.IGNORECASE)

# Program and DLLs of every process that was started from the folder in FEM3D_ZIP_TEST.
LIST_MODULES = """
[Console]::OutputEncoding = [Text.Encoding]::UTF8
Get-Process | Where-Object { $_.Path -and $_.Path.StartsWith($env:FEM3D_ZIP_TEST, 'OrdinalIgnoreCase') } |
  ForEach-Object { $_.Path; $_.Modules | ForEach-Object { $_.FileName } }
"""

# Run by the Python of the zip. The mesher works in its own process, too briefly for loaded_files() to see it reliably.
ANALYSIS = """
import sys
from netgen.occ import Box
sys.path.insert(0, sys.argv[1])
from fem3d_tools import ToolRunner
Box((0, 0, 0), (20, 10, 3)).WriteStep("plate.step")
runner = ToolRunner()
for name, arguments in [
        ("import_cad", {"path": "plate.step"}),
        ("generate_mesh", {"element_size": 0.002}),
        ("set_material", {"name": "steel", "conductivity": 50.0}),
        ("fix_temperature", {"surface": "xmin", "temperature": 300.0}),
        ("add_heat_flux", {"surface": "xmax", "flux": 10000.0}),
        ("solve_steady", {}),
        ("export_vtk", {"path": "result"})]:
    answer = runner.call(name, arguments)
    if not answer["ok"]:
        sys.exit(f"{name}: {answer}")
    if name == "solve_steady":
        hottest = answer["result"]["max_temperature"]
        print("Analysis: hottest point", hottest, "K")
        if abs(hottest - 304.0) > 1e-3:             # 300 K + flux * length / conductivity
            sys.exit("expected 304 K")
"""


def loaded_files(root: Path) -> set[str]:
    result = subprocess.run(["powershell", "-NoProfile", "-Command", LIST_MODULES], capture_output=True, encoding="utf-8",
                            errors="replace", env={**os.environ, "FEM3D_ZIP_TEST": f"{root}\\"})
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def bare_environment(home: Path) -> dict[str, str]:
    windows = os.environ["SystemRoot"]
    folders = dict.fromkeys(("TEMP", "TMP", "USERPROFILE", "APPDATA", "LOCALAPPDATA"), str(home))
    return {"SystemRoot": windows, "windir": windows, "SystemDrive": home.drive, "PATH": f"{windows}\\System32", **folders}


def run(command: list[str], root: Path, environment: dict[str, str], seconds: float) -> tuple[int | None, set[str]]:
    """The exit code (None: still running after this time, then stopped) and all files that were loaded."""
    process = subprocess.Popen(command, cwd=environment["TEMP"], env=environment)
    files: set[str] = set()
    end = time.monotonic() + seconds
    try:
        while process.poll() is None and time.monotonic() < end:
            files |= loaded_files(root)
            time.sleep(0.3)
        return process.poll(), files
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


def file_errors(files: set[str], root: Path, needed: list[str]) -> list[str]:
    own = f"{root}\\".lower()
    windows = os.environ["SystemRoot"].lower() + "\\"
    defender = "\\microsoft\\windows defender\\"        # the virus scanner loads itself into programs
    errors = []
    for file in sorted(files):
        low = file.lower()
        if low.startswith(own) or defender in low:
            continue
        if not low.startswith(windows):
            errors.append(f"loaded from outside the zip: {file}")
        elif RUNTIME.match(Path(file).name):
            errors.append(f"C++ runtime taken from Windows, not from the zip: {file}")
    names = {Path(file).name.lower() for file in files if file.lower().startswith(own)}
    return errors + [f"never loaded from the zip: {name}" for name in needed if not any(n.startswith(name) for n in names)]


# Parts of Qt that are under the GPL, not the LGPL.
GPL_QT = re.compile(r"(Qt6|qmldbg_)?(Quick3D|Charts|DataVisualization|Graphs|Lottie|NetworkAuth|QuickTimeline|ShaderTools|VirtualKeyboard|"
                    r"WaylandCompositor|HttpServer)", re.IGNORECASE)
LICENCES = ["FEMi3D.txt", "Python.txt", "opencascade.txt", "Qt/LGPL-3.0-only.txt", "Qt/GPL-3.0-only.txt", "Qt/qtbase-6.12.1.spdx",
             "netgen-mesher/LICENSE", "nanobind.txt", "netgen_occt/LICENSE_LGPL_21.txt",
            "numpy/LICENSE.txt"]


def content_errors(root: Path) -> list[str]:
    """What must not be given to others, and licence texts that are missing."""
    user = re.compile(rb"[\\/]Users[\\/]" + re.escape(Path.home().name.encode()) + rb"[\\/]", re.IGNORECASE)
    # GitHub's machines all have the same user. NumPy was built on one, so its files have that name too.
    personal = os.environ.get("GITHUB_ACTIONS") != "true"
    errors = []
    for file in root.rglob("*"):
        if not file.is_file():
            continue
        name = file.relative_to(root)
        if "gmsh" in file.name.lower():
            errors.append(f"named after Gmsh, which is not part of FEMi3D: {name}")
        if name.parts[0] == "bin" and (GPL_QT.match(file.name) or file.name.lower() == "qmldbg_quick3dprofiler.dll"):
            errors.append(f"part of Qt under the GPL: {name}")
        if personal and user.search(file.read_bytes()):
            errors.append(f"contains your user name: {name}")
    needed = LICENCES + (["IntelMKL/license.rtf", "IntelOpenMP/LICENSE.rtf"] if list(root.rglob("libiomp5md.dll")) else [])
    return errors + [f"licence missing: {name}" for name in needed
                     if not (root / "licenses" / name).is_file()]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("zip", type=Path)
    parser.add_argument("tests", type=Path)
    parser.add_argument("--opengl", type=Path)
    parser.add_argument("--pictures", type=Path)
    options = parser.parse_args()
    errors = []
    # The space and the umlaut are on purpose: users have such folders.
    with tempfile.TemporaryDirectory(prefix="FEMi3D Prüfung ", ignore_cleanup_errors=True) as name:
        folder = Path(name).resolve()
        home = folder / "home"
        home.mkdir()
        with zipfile.ZipFile(options.zip) as archive:
            archive.extractall(folder)
        root = next(path for path in folder.iterdir() if path != home)
        programs = root / "bin"
        errors += content_errors(root)
        if options.opengl:
            shutil.copy2(options.opengl, programs / "opengl32.dll")
        environment = bare_environment(home)

        code, files = run([str(programs / "femi3d_workbench.exe")], root, environment, WORKBENCH_SECONDS)
        if code is not None:
            errors.append(f"the workbench ended by itself with code {code}")
        errors += file_errors(files, root, ["femi3d_workbench.exe", "python.exe", "pyfem3d", "msvcp140.dll"])
        print(f"Workbench: {len(files)} files loaded", flush=True)

        python = [str(root / "python" / "python.exe"), "-c", ANALYSIS, str(root / "ThermalSolver" / "python")]
        code, files = run(python, root, environment, TEST_SECONDS)
        if code != 0:
            errors.append(f"the analysis ended with code {code}")
        errors += file_errors(files, root, [])

        for file in ("tst_workbench.exe", "Qt6Test.dll"):       # not in the zip
            shutil.copy2(options.tests / file, programs / file)
        if options.pictures:
            options.pictures.mkdir(parents=True, exist_ok=True)
            environment["FEM3D_TEST_SHOTS"] = str(options.pictures.resolve())
        report = home / "report.txt"
        code, files = run([str(programs / "tst_workbench.exe"), "-o", f"{report},txt"], root, environment, TEST_SECONDS)
        print(report.read_text(encoding="utf-8", errors="replace") if report.exists() else "no test report")
        if code != 0:
            errors.append(f"the window tests ended with code {code}" if code is not None else "the window tests took too long")
        errors += file_errors(files, root, ["tst_workbench.exe", "python.exe", "pyfem3d"])

    for error in errors:
        print("ERROR:", error)
    print("The zip FAILED" if errors else "The zip works")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
