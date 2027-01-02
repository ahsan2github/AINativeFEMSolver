FEMi3D: heat conduction in 3D parts
==================================

Start:   bin\femi3d_workbench.exe

Needs 64-bit Windows 10 or 11 and a graphics driver with OpenGL 3.3 or newer. Nothing has to be installed. Unpack the whole
zip first, into a folder where you may write, such as Documents. Do not start the program from inside the zip.

Chat: optional. Install LM Studio (lmstudio.ai), download a model there, and choose it in the workbench under Settings.
Geometry, meshing and the analysis work without it.

Results that you export with only a name, without a folder, are written to the folder ThermalSolver.

If something goes wrong: start  bin\femi3d_workbench.exe --debug  and repeat it. The folder %LOCALAPPDATA%\FEMi3D\Workbench\logs
then has log files. They contain your model data, but no chat text.

If Windows says that it protected your PC: the program is not signed. "More info" shows the button to run it anyway.

Licences
--------
FEMi3D itself is under the MIT licence, see licenses\FEMi3D.txt. It uses these libraries, which have their own licences. All texts
are in the folder licenses.

  Qt 6.12.1                         GNU LGPL, version 3
  Open CASCADE 8.0.1                GNU LGPL, version 2.1     in "bin"
  Open CASCADE 8.0.1 for Netgen     GNU LGPL, version 2.1     in "python\bin"
  Netgen 6.2.2608-150               GNU LGPL, version 2.1
  Eigen 3.4.0                       MPL, version 2.0
  Intel oneMKL                      Intel Simplified Software License (only if the folder licenses\IntelMKL exists)
  Intel OpenMP runtime              Intel End User License Agreement (only if the folder licenses\IntelOpenMP exists)
  Python, NumPy and others          permissive licences

The source code of the first five is in the file FEMi3D-...-sources.zip, which is offered at the same place as this package. The
projects also publish it:
  https://download.qt.io/archive/qt/6.12/6.12.1/submodules/
  https://github.com/Open-Cascade-SAS/OCCT    tag V8_0_1
  https://github.com/NGSolve/OCCT             commit 72076a2e13dd
  https://github.com/NGSolve/netgen           commit d2bf6b4bba5b
  https://gitlab.com/libeigen/eigen           tag 3.4.0

You may replace the DLLs of Qt and Open CASCADE in "bin", and those of Netgen and Open CASCADE in "python", by your own builds, and
you may reverse engineer FEMi3D to debug such changes. This does not include the Intel OpenMP runtime, libiomp5md.dll: you may not
reverse engineer, decompile or disassemble that file.
