@echo off
rem Configure, build and test FEM3D with MSVC. Double-click or run from any prompt.
rem Build files go to ..\FEM3D-build (outside the source folder); everything is logged to build_msvc.log.
setlocal EnableDelayedExpansion
cd /d "%~dp0"
set "SRC=%~dp0."
set "BUILD=%~dp0..\FEM3D-build"
set "LOG=%~dp0build_msvc.log"
echo FEM3D MSVC build, %date% %time% > "%LOG%"

rem ---- find Visual Studio / Build Tools with the C++ toolset and load its environment
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo ERROR: vswhere.exe not found - are the Visual Studio Build Tools installed? >> "%LOG%"
  goto :done
)
set "VSPATH="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH (
  echo ERROR: no Visual Studio installation with the C++ x64 tools found >> "%LOG%"
  goto :done
)
echo Visual Studio: %VSPATH% >> "%LOG%"
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >> "%LOG%" 2>&1

echo. >> "%LOG%"
echo ==== tools >> "%LOG%"
where cl cmake git >> "%LOG%" 2>&1
cmake --version >> "%LOG%" 2>&1

rem ---- Python (optional: the pyfem3d module is built only if Python is found)
set "PYEXE="
for /f "usebackq tokens=*" %%p in (`python -c "import sys; print(sys.executable)" 2^>nul`) do set "PYEXE=%%p"
if defined PYEXE (
  echo Python: !PYEXE! >> "%LOG%"
  "!PYEXE!" --version >> "%LOG%" 2>&1
  set "PYARG=-DPython_EXECUTABLE=!PYEXE!"
) else (
  echo Python: not found - pyfem3d will not be built >> "%LOG%"
  set "PYARG="
)

echo. >> "%LOG%"
echo ==== configure >> "%LOG%"
cmake -S "%SRC%" -B "%BUILD%" -A x64 %PYARG% >> "%LOG%" 2>&1
echo CONFIGURE_EXIT=!errorlevel! >> "%LOG%"

echo. >> "%LOG%"
echo ==== build >> "%LOG%"
cmake --build "%BUILD%" --config Release --parallel >> "%LOG%" 2>&1
echo BUILD_EXIT=!errorlevel! >> "%LOG%"

echo. >> "%LOG%"
echo ==== C++ tests >> "%LOG%"
ctest --test-dir "%BUILD%" -C Release --output-on-failure >> "%LOG%" 2>&1
echo CTEST_EXIT=!errorlevel! >> "%LOG%"

if defined PYEXE (
  echo. >> "%LOG%"
  echo ==== Python tests >> "%LOG%"
  "!PYEXE!" -m pip install --user --quiet jsonschema pytest >> "%LOG%" 2>&1
  set "PYFEM3D_PATH=%BUILD%\src\Release"
  dir /b "!PYFEM3D_PATH!\pyfem3d*" >> "%LOG%" 2>&1
  "!PYEXE!" -m pytest -q -p no:cacheprovider tests\python >> "%LOG%" 2>&1
  echo PYTEST_EXIT=!errorlevel! >> "%LOG%"
)

:done
echo. >> "%LOG%"
echo ==== finished %date% %time% >> "%LOG%"
echo Done. Results are in build_msvc.log
pause
