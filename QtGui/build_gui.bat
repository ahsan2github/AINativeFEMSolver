@echo off
rem Configure and build the FEMi3D Workbench with MSVC 2022 and the Qt kit in C:\Qt, then run its tests.
rem   build_gui.bat        build
rem   build_gui.bat run    build and start
setlocal
if not defined QT_DIR set "QT_DIR=C:\Qt\6.12.1\msvc2022_64"
if not defined QT_TOOLS set "QT_TOOLS=C:\Qt\Tools"
if not exist "%QT_DIR%\bin\Qt6Core.dll" (
    echo ERROR: no Qt in %QT_DIR%. Install the "MSVC 2022 64-bit" kit or set QT_DIR.
    exit /b 1
)
rem Visual Studio 2022, also when a newer version is installed: Qt, the solver and OCCT use the same compiler.
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
set "VSPATH="
for /f "usebackq tokens=*" %%i in (`vswhere -latest -products * -version "[17.0,18.0)" -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH (
    echo ERROR: Visual Studio 2022 not found.
    exit /b 1
)
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
rem The same CMake as in how-to-build.md, not the one of Qt: vcpkg builds all libraries again for another CMake version.
set "PATH=%ProgramFiles%\CMake\bin;%QT_TOOLS%\Ninja;%PATH%"
rem Outside the source folder, like the solver. Programs built inside QtGui would inherit its Low integrity label.
set "BUILD=%~dp0..\FEM3D-build\gui_msvc"
rem CMake also installs the libraries of ..\vcpkg.json. The first time this builds OCCT, which is slow.
cmake -S "%~dp0." -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%QT_DIR%" -DCMAKE_CXX_COMPILER=cl || exit /b 1
cmake --build "%BUILD%" || exit /b 1
ctest --test-dir "%BUILD%" --output-on-failure || exit /b 1
if /i "%~1"=="run" start "" "%BUILD%\femi3d_workbench.exe"
