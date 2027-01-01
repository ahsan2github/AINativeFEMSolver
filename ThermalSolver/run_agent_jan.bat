@echo off
rem Run the FEMi3D agent against Jan (localhost:1337). Usage: run_agent_jan.bat [extra orchestrator.py options]
cd /d "%~dp0"
set "PY=C:\Users\ahsan\AppData\Local\Python\pythoncore-3.15-64\python.exe"
if defined JAN_API_KEY if not defined FEM3D_API_KEY set "FEM3D_API_KEY=%JAN_API_KEY%"
"%PY%" python\orchestrator.py --model Qwen3_8-9B-Q6_K %* @examples\plate_laser_problem.txt
pause
