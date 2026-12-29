@echo off
rem Sets up the C++ compiler of the newest Visual Studio 2022 or its Build Tools. usage: vcvars.cmd x86^|x64
set VS=
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS echo Visual Studio with the C++ tools not found& exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" %1 >nul 2>nul
