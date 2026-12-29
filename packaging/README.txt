FEM3D: heat conduction in 3D parts
==================================

Start:   bin\fem3d_workbench.exe

Needs 64-bit Windows 10 or 11 and a graphics driver with OpenGL 3.3 or newer. Nothing has to be installed. Unpack the whole
zip first, into a folder where you may write, such as Documents. Do not start the program from inside the zip.

Chat: optional. Install LM Studio (lmstudio.ai), download a model there, and choose it in the workbench under Settings.
Geometry, meshing and the analysis work without it.

Results that you export with only a name, without a folder, are written to the folder ThermalSolver.

If something goes wrong: start  bin\fem3d_workbench.exe --debug  and repeat it. The folder %LOCALAPPDATA%\FEM3D\Workbench\logs
then has log files. They contain your model data, but no chat text.

If Windows says that it protected your PC: the program is not signed. "More info" shows the button to run it anyway.

The source code of FEM3D is under the MIT licence, see licenses\FEM3D.txt. The libraries in this package have their own licences,
which are in the same folder. Gmsh is free software under the GNU General Public License; its source code is at
https://gmsh.info. Qt is used under the GNU Lesser General Public License, version 3; its source code is at
https://download.qt.io. Its DLLs in "bin" may be replaced by your own build.
