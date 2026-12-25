@echo off
rem End-to-end test of the chat with a real model. Usage: test_chat.bat model.gguf [prompt.txt expected-text]
rem Log and pictures of the window: ..\FEM3D-build\gui_msvc\chat.txt and shots_chat.
setlocal
set "FEM3D_TEST_MODEL=%~1"
if not "%~2"=="" set "FEM3D_TEST_PROMPT=%~f2"
if not "%~3"=="" set "FEM3D_TEST_ANSWER=%~3"
cd /d "%~dp0..\FEM3D-build\gui_msvc"
if not exist shots_chat mkdir shots_chat
set "FEM3D_TEST_SHOTS=shots_chat"
.\tst_workbench.exe -o chat.txt,txt analysisByChat
echo EXIT=%errorlevel%
