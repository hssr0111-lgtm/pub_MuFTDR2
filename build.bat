@echo off
rem +++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
rem   System  : MuFTDR2 time-series data viewer (build)
rem   File    : build.bat
rem   Purpose : configure, build and test with a CMake preset
rem   Created : 2026/12/22  Hiroaki Watanabe
rem +++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
rem Usage: build.bat [debug^|release]   (default: debug)
rem Clears INCLUDE/LIB for this process only, because they may point to VC98.
rem Keep the environment changes local to this script.
setlocal
rem Drop the compiler search paths.
set "INCLUDE="
set "LIB="
rem Select the preset from the first argument.
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=debug"
rem Run from the folder of this script.
cd /d "%~dp0"
rem Configure only when the build folder is not ready.
if not exist "build\%PRESET%\build.ninja" (
	cmake --preset %PRESET% || exit /b 1
)
rem Build.
cmake --build --preset %PRESET% || exit /b 1
rem Run the tests (6 in parallel).
ctest --preset %PRESET% -j 6 || exit /b 1
