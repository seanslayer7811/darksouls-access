@echo off
rem Builds and runs the beacon simulator: tools\sim\report.txt lists every sticking point.
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat" >nul 2>nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
cl /nologo /std:c++17 /EHsc /O2 /W3 /DUNICODE /D_UNICODE sim.cpp /Fobuild\sim.obj /Febuild\sim.exe >build\compile.log 2>&1
if errorlevel 1 (type build\compile.log & exit /b 1)
build\sim.exe ..\..\data report.txt
