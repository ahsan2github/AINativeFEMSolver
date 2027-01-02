# FEMi3D

Heat conduction in 3D parts: a finite element solver in C++ with a Qt workbench and an optional assistant that runs on a local
language model. For 64-bit Windows.

## Download

Get `FEMi3D-...-win64.zip` from the [Releases page](https://github.com/ahsan2github/AINativeFEMSolver/releases), unpack the whole zip and
start `bin\femi3d_workbench.exe`. It needs Windows 10 or 11 and a graphics driver with OpenGL 3.3; nothing has to be installed. The
program is not signed: if Windows shows a warning, choose "More info", then "Run anyway". The rest of this page is for building it yourself.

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
.\FEM3D-build\QtGui\Release\femi3d_workbench.exe
```

Keep the folder name `FEM3D-build`: the programs look for each other there.

Tests:

```powershell
ctest --test-dir FEM3D-build -C Release --output-on-failure
python -m pytest -q -p no:cacheprovider ThermalSolver/tests/python Meshing/tests
```

## Make a release

`python packaging/make_release.py` builds and tests everything, makes the zip for other computers, tests that too, and collects the source
code of the LGPL libraries. The files are then in the folder `release`. On GitHub, pushing a tag such as `v1.0` does the same and
publishes them on the Releases page. The tag must match the version in `CMakeLists.txt`.

## Intel oneMKL (optional)

Without it, FEMi3D solves with Eigen. With it, it uses PARDISO, which was about 8 to 14 times faster on a mesh of 32,500 nodes.
oneMKL is not part of this repository and has its own licence from Intel. Install it in one of these ways:

- the [Intel oneAPI installer](https://www.intel.com/content/www/us/en/developer/tools/oneapi/onemkl-download.html), with the
  compiler's OpenMP runtime (both are in the Base Toolkit), or
- `python -m pip install mkl-static`, with the same Python as above.

Then configure and build again. CMake prints `PARDISO: MKL in ...` if it found oneMKL. For another folder, add
`-DFEM3D_MKL_ROOT=<folder with include and lib>`; to build without it, add `-DFEM3D_USE_MKL=OFF`.

## Netgen

Netgen makes the tetrahedral meshes. It is not part of this repository: `pip install -r requirements.txt` in the build steps gets it.
FEMi3D uses it through its Python interface, in a separate process (`Meshing/python/meshing/netgen_worker.py`).

## Licence

The source code of FEMi3D is under the [MIT licence](LICENSE). `ThermalSolver/thirdparty/pybind11` is a copy of pybind11 with
[its own licence](ThermalSolver/thirdparty/pybind11/LICENSE). Libraries that you install for the build keep their own licences.

**If you give a built program to others**, other terms than MIT apply:

- **Netgen, Qt and Open CASCADE** are under the GNU LGPL and come as separate DLLs. Include their licence texts and offer their source
  code with the program. `make_release.py` takes care of both.
- **Intel oneMKL** is not open source, but may be passed on unchanged with its licence text. To leave it out, configure with
  `-DFEM3D_USE_MKL=OFF`. Its OpenMP runtime, `libiomp5md.dll`, has a stricter licence: users may not reverse engineer that file
  (`packaging/README.txt` says so).

For your own use on your own computer you can combine all of them.
