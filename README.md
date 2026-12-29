# FEM3D

Heat conduction in 3D parts: a finite element solver in C++ with a Qt workbench and an optional assistant that runs on a local
language model. For 64-bit Windows.

This repository has only source code. There are no ready-made programs to download, and the libraries below are installed separately.

## What you need

| Tool | Used for |
| --- | --- |
| Visual Studio 2022 with "Desktop development with C++" and "vcpkg package manager" | compiler, C++ libraries |
| CMake 3.21 or newer | creates the solution |
| Python 3.15 | solver module, meshing |
| Qt 6.12.1, kit "MSVC 2022 64-bit", in `C:\Qt` | workbench (another folder: `-DFEM3D_QT=<folder>`) |
| Intel oneMKL | optional, faster solver, see below |
| LM Studio and a model | optional, chat |

## Build

In PowerShell, in the folder of this repository. The first configure step takes long, because it compiles Open CASCADE.

```powershell
python -m pip install -r requirements.txt
cmake -S . -B FEM3D-build -G "Visual Studio 17 2022" -A x64 "-DPython_EXECUTABLE=<path of python.exe, with / instead of \>"
cmake --build FEM3D-build --config Release --parallel
.\FEM3D-build\QtGui\Release\fem3d_workbench.exe
```

Keep the folder name `FEM3D-build`: the programs look for each other there.

Tests:

```powershell
ctest --test-dir FEM3D-build -C Release --output-on-failure
python -m pytest -q -p no:cacheprovider ThermalSolver/tests/python Meshing/tests
```

## Intel oneMKL (optional)

Without it, FEM3D solves with Eigen. With it, it uses PARDISO, which was about 8 to 14 times faster on a mesh of 32,500 nodes.
oneMKL is not part of this repository and has its own licence from Intel. Install it in one of these ways:

- the [Intel oneAPI installer](https://www.intel.com/content/www/us/en/developer/tools/oneapi/onemkl-download.html), with the
  compiler's OpenMP runtime (both are in the Base Toolkit), or
- `python -m pip install mkl-static`, with the same Python as above.

Then configure and build again. CMake prints `PARDISO: MKL in ...` if it found oneMKL. For another folder, add
`-DFEM3D_MKL_ROOT=<folder with include and lib>`; to build without it, add `-DFEM3D_USE_MKL=OFF`.

## Gmsh

Gmsh makes the tetrahedral meshes. It is not part of this repository: `pip install -r requirements.txt` in the build steps gets it.
FEM3D uses it through its Python SDK, in a separate process (`Meshing/python/meshing/gmsh_worker.py`).

## Licence

The source code of FEM3D is under the [MIT licence](LICENSE). `ThermalSolver/thirdparty/pybind11` is a copy of pybind11 with
[its own licence](ThermalSolver/thirdparty/pybind11/LICENSE). Libraries that you install for the build keep their own licences.

**If you give a built program to others**, other terms than MIT apply:

- **Gmsh** is under the GNU General Public License (its licence file: GPL 2 or later; the Python package installed here says AGPL 3
  or later, so follow that one if in doubt). MIT is compatible with it, so the source files here stay MIT, but treat a package
  that contains FEM3D and Gmsh as a whole as under that licence, and give its users the complete source code.
- **Intel oneMKL** is not open source. Leave it out of a package that contains Gmsh: configure with `-DFEM3D_USE_MKL=OFF`.
- **Qt** and Open CASCADE are under the LGPL, with their own conditions.

For your own use on your own computer you can combine all of them.
