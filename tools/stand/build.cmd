@echo off
rem Builds work\stand\stand.exe, which draws the clouds with the renderer of the DLL outside the game.
call "%~dp0..\vcvars.cmd" x64 || exit /b 1
set R=%~dp0..\..
if not exist "%R%\work\stand" mkdir "%R%\work\stand"
cd /d "%R%\work\stand"
cl /nologo /MP /std:c++20 /O2 /EHsc /DNDEBUG /DNOMINMAX "%~dp0stand.cpp" "%R%\src\Renderer.cpp" "%R%\src\RegionPicture.cpp" /Fe:stand.exe /link d3dcompiler.lib d3d11.lib dxguid.lib ole32.lib windowscodecs.lib || exit /b 1
