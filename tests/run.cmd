@echo off
call "%~dp0..\tools\vcvars.cmd" x86 || exit /b 1
set R=%~dp0..
if not exist "%R%\work\test" mkdir "%R%\work\test"
cd /d "%R%\work\test"
cl /nologo /utf-8 /std:c++20 /EHsc /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I"%R%\external\gzcom-dll\gzcom-dll\include" "%~dp0test_plugin.cpp" "%R%\src\StockClouds.cpp" "%R%\src\Log.cpp" "%R%\src\CloudField.cpp" "%R%\src\Gust.cpp" "%R%\src\Sky.cpp" "%R%\src\Settings.cpp" "%R%\src\Driver.cpp" "%R%\src\Renderer.cpp" "%R%\src\RegionPicture.cpp" /Fe:test_plugin.exe /link /BASE:0x00400000 /FIXED /DYNAMICBASE:NO d3d11.lib dxguid.lib user32.lib || exit /b 1
.\test_plugin.exe "%R%\build\SC4VolumetricClouds.dll"
