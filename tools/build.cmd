@echo off
setlocal
set "W=%~dp0.."
if "%B%"=="" set "B=%W%\build"
set "VS=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools"
set "CM=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake"
call "%VS%\VC\Auxiliary\Build\vcvarsamd64_x86.bat" >nul || exit /b 1
if not exist "%W%\logs" mkdir "%W%\logs"
cd /d "%B%" || exit /b 1
"%CM%\CMake\bin\cmake.exe" -S . -B obj -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_MAKE_PROGRAM=%CM%\Ninja\ninja.exe" > "%W%\logs\configure.log" 2>&1 || exit /b 2
"%CM%\Ninja\ninja.exe" -C obj -k 0 > "%W%\logs\build.log" 2>&1 || exit /b 3
exit /b 0
