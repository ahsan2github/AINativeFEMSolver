@echo off
rem Downloads and builds the version of OCCT named in vcpkg.json, with the vcpkg of Visual Studio. Slow, but only once.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSPATH=%%i"
set "VCPKG=%VSPATH%\VC\vcpkg\vcpkg.exe"
if not exist "%VCPKG%" (
    echo ERROR: vcpkg not found. Add "vcpkg package manager" in the Visual Studio Installer.
    exit /b 1
)
rem Always the same vcpkg folder: found from another one, vcpkg uses other scripts and builds everything again.
"%VCPKG%" install "--vcpkg-root=%VSPATH%\VC\vcpkg" --triplet x64-windows-release --host-triplet x64-windows-release ^
    "--x-manifest-root=%~dp0." "--x-install-root=%~dp0..\FEM3D-build\vcpkg_installed"
