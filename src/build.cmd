@echo off
rem Builds build\SC4VolumetricClouds.dll (x86). Copies nothing into the game folder.
call "%~dp0..\tools\vcvars.cmd" x86 || exit /b 1
set R=%~dp0..
set G=%R%\external\gzcom-dll\gzcom-dll
rem The menu first: the DLL needs the numbers of its controls
set PYTHON=python
rem The name may lead to the Microsoft Store only
python -c "" >nul 2>nul || for /d %%p in ("%LOCALAPPDATA%\Programs\Python\Python3*") do set PYTHON="%%p\python.exe"
%PYTHON% -I "%~dp0..\tools\menu\make_menu.py" >nul || exit /b 1
if not exist "%R%\build\obj" mkdir "%R%\build\obj"
cd /d "%R%\build\obj"
cl /nologo /MP /c /utf-8 /std:c++20 /O2 /EHsc /MT /DNDEBUG /DWIN32 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /W3 /I"%G%\include" "%~dp0*.cpp" "%G%\src\SC4UI.cpp" "%G%\src\SC4AutoGamePause.cpp" "%G%\src\cRZ*.cpp" "%G%\src\cS3D*.cpp" "%G%\src\StringResourceManager.cpp" "%G%\src\ScriptedDialogWinProcBase.cpp" "%G%\src\SCLuaUtil.cpp" "%G%\src\SC4String.cpp" "%G%\src\STLPORTCharString.cpp" || exit /b 1
rc /nologo /fo Version.res "%~dp0Version.rc" || exit /b 1
link /nologo /DLL /MACHINE:X86 /OPT:REF /OPT:ICF /OUT:"%R%\build\SC4VolumetricClouds.dll" *.obj Version.res user32.lib dxguid.lib || exit /b 1
echo built
