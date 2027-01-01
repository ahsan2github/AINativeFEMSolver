@echo off
rem Configure, build and test all of FEMi3D (..\CMakeLists.txt) with MSVC. Double-click or run from any prompt.
rem Uses the Visual Studio CMake generator (no developer prompt needed) and the CMake that ships with
rem Visual Studio. Build files go to ..\FEM3D-build; everything is logged to build_msvc.log.
setlocal
cd /d "%~dp0"
set "SRC=%~dp0.."
set "BUILD=%~dp0..\FEM3D-build"
set "LOG=%~dp0build_msvc.log"
echo FEMi3D MSVC build, %date% %time% > "%LOG%"

echo [1/6] Looking for Visual Studio...
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :novs
set "VSPATH="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if "%VSPATH%"=="" goto :novs
echo Visual Studio: %VSPATH% >> "%LOG%"

rem CMake: on PATH, bundled with Visual Studio ("C++ CMake tools for Windows"), or a standalone install.
set "CMAKE="
for /f "usebackq tokens=*" %%c in (`where cmake 2^>nul`) do if not defined CMAKE set "CMAKE=%%c"
if not defined CMAKE if exist "%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "CMAKE=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not defined CMAKE if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "CMAKE=%ProgramFiles%\CMake\bin\cmake.exe"
if not defined CMAKE if exist "%LOCALAPPDATA%\Programs\CMake\bin\cmake.exe" set "CMAKE=%LOCALAPPDATA%\Programs\CMake\bin\cmake.exe"
if not defined CMAKE goto :nocmake
for %%d in ("%CMAKE%") do set "CTEST=%%~dpdctest.exe"
echo CMake: %CMAKE% >> "%LOG%"
"%CMAKE%" --version >> "%LOG%" 2>&1

echo [2/6] Looking for Python...
set "PYEXE="
for /f "usebackq tokens=*" %%p in (`python -c "import sys; print^(sys.executable^)" 2^>nul`) do set "PYEXE=%%p"
if not defined PYEXE for /f "usebackq tokens=*" %%p in (`py -3 -c "import sys; print^(sys.executable^)" 2^>nul`) do set "PYEXE=%%p"
set "PYARG="
if "%PYEXE%"=="" goto :nopython
echo Python: %PYEXE% >> "%LOG%"
"%PYEXE%" --version >> "%LOG%" 2>&1
set PYARG="-DPython_EXECUTABLE=%PYEXE%"
goto :configure
:nopython
echo Python: not found - pyfem3d will not be built >> "%LOG%"

:configure
echo [3/6] Configuring...
echo. >> "%LOG%"
echo ==== configure >> "%LOG%"
"%CMAKE%" -S "%SRC%" -B "%BUILD%" -G "Visual Studio 17 2022" -A x64 %PYARG% >> "%LOG%" 2>&1
echo CONFIGURE_EXIT=%errorlevel% >> "%LOG%"
rem No python on PATH: use the interpreter CMake found (it built pyfem3d for that one).
if not "%PYEXE%"=="" goto :mkl
for /f "tokens=2 delims==" %%p in ('findstr /b /c:"Python_EXECUTABLE:" "%BUILD%\CMakeCache.txt" 2^>nul') do set "PYEXE=%%p"
if "%PYEXE%"=="" for /f "tokens=2 delims==" %%p in ('findstr /b /c:"_Python_EXECUTABLE:" "%BUILD%\CMakeCache.txt" 2^>nul') do set "PYEXE=%%p"
if not "%PYEXE%"=="" echo Python from the CMake cache: %PYEXE% >> "%LOG%"
:mkl
if "%PYEXE%"=="" goto :build
rem Intel MKL for the PARDISO solver: optional, about 260 MB the first time. Without it the build still works.
echo       Checking Intel MKL, the first download takes a few minutes...
echo. >> "%LOG%"
echo ==== MKL >> "%LOG%"
"%PYEXE%" -m pip install --user --quiet mkl-static >> "%LOG%" 2>&1
echo MKL_EXIT=%errorlevel% >> "%LOG%"
"%CMAKE%" -S "%SRC%" -B "%BUILD%" >> "%LOG%" 2>&1
echo RECONFIGURE_EXIT=%errorlevel% >> "%LOG%"
:build

echo [4/6] Building (first build takes a few minutes)...
echo. >> "%LOG%"
echo ==== build >> "%LOG%"
"%CMAKE%" --build "%BUILD%" --config Release --parallel >> "%LOG%" 2>&1
echo BUILD_EXIT=%errorlevel% >> "%LOG%"

echo [5/6] C++ tests...
echo. >> "%LOG%"
echo ==== C++ tests >> "%LOG%"
"%CTEST%" --test-dir "%BUILD%" -C Release --output-on-failure >> "%LOG%" 2>&1
echo CTEST_EXIT=%errorlevel% >> "%LOG%"

if "%PYEXE%"=="" goto :done
echo [6/6] Python tests...
echo. >> "%LOG%"
echo ==== Python tests >> "%LOG%"
"%PYEXE%" -m pip install --user --quiet -r "%~dp0..\requirements.txt" >> "%LOG%" 2>&1
set "PYFEM3D_PATH=%BUILD%\src\Release"
dir /b "%PYFEM3D_PATH%\pyfem3d*" >> "%LOG%" 2>&1
"%PYEXE%" -m pytest -q -p no:cacheprovider tests\python ..\Meshing\tests >> "%LOG%" 2>&1
echo PYTEST_EXIT=%errorlevel% >> "%LOG%"
goto :done

:novs
echo ERROR: no Visual Studio installation with the C++ x64 tools found >> "%LOG%"
echo ERROR: no Visual Studio installation with the C++ x64 tools found
goto :done

:nocmake
echo ERROR: CMake not found (PATH, Visual Studio, Program Files). >> "%LOG%"
echo ERROR: CMake not found. Install it with:  winget install Kitware.CMake
echo        or add "C++ CMake tools for Windows" in the Visual Studio Installer.

:done
echo. >> "%LOG%"
echo ==== finished %date% %time% >> "%LOG%"
echo Done. Results are in build_msvc.log
pause
