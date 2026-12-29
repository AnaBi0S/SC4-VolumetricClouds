@echo off
rem Builds work\bake\bake.exe and bakes the shader into src\generated\Shader.h.
call "%~dp0..\vcvars.cmd" x64 || exit /b 1
set R=%~dp0..\..
if not exist "%R%\work\bake" mkdir "%R%\work\bake"
if not exist "%R%\src\generated" mkdir "%R%\src\generated"
cd /d "%R%\work\bake"
cl /nologo /std:c++20 /O2 /EHsc /DNOMINMAX "%~dp0bake.cpp" /Fe:bake.exe /link d3dcompiler.lib dxguid.lib || exit /b 1
.\bake.exe "%R%\shaders\SC4VolumetricClouds.hlsl" "%R%\src\generated\Shader.h" || exit /b 1
