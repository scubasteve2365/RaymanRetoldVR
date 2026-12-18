@echo off
rem Builds build\version.dll (Release, x64) with MSVC Build Tools 2022 on the test PC.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
cmake -S . -B ..\build\cmake -A x64 >nul || exit /b 1
cmake --build ..\build\cmake --config Release || exit /b 1
