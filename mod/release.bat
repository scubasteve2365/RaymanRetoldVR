@echo off
rem Builds the player version of version.dll (no lab commands, no lab probes) into build\release, then the install zip.
rem Usage: release.bat 1.0
setlocal
set "VER=%~1"
if "%VER%"=="" set "VER=1.0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
cmake -S . -B ..\build\cmake_release -A x64 -DRRVR_RELEASE=ON -DRRVR_VERSION="%VER%" >nul || exit /b 1
cmake --build ..\build\cmake_release --config Release || exit /b 1
py -3.12 ..\install\make_package.py "%VER%" || exit /b 1
