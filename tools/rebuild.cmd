@echo off
rem Rebuild everything from the pristine SDK extraction (sdk\) and our patches only.
rem Replaces only the generated folders src\, build\obj and build\bin in this work folder.
rem "rebuild.cmd release": test hooks off, C++ runtime linked in, built in build-release\ and copied
rem to release\SplitScreen\ (never into the test copy).
setlocal
set "W=%~dp0.."
set "B=%W%\build"
set "OUT=%W%\game\SplitScreen"
set "SPLIT_RELEASE="
if /i "%~1"=="release" (
  set "B=%W%\build-release"
  set "OUT=%W%\release\SplitScreen"
  set "SPLIT_RELEASE=1"
)
if not exist "%W%\sdk\Game\Game.sln" exit /b 1
if exist "%W%\src" rmdir /s /q "%W%\src"
if exist "%B%\obj" rmdir /s /q "%B%\obj"
if exist "%B%\bin" rmdir /s /q "%B%\bin"
for %%D in (Game engine libs) do (
  robocopy "%W%\sdk\%%D" "%W%\src\%%D" /E /MT:8 /NJH /NJS /NFL /NDL /NP >nul
  if errorlevel 8 exit /b 2
)
python -I "%~dp0port_vc143.py" "%W%\src" || exit /b 3
python -I "%~dp0patch_diag.py" "%W%\src" || exit /b 4
python -I "%~dp0patch_split.py" "%W%\src" || exit /b 5
python -I "%~dp0patch_fixes.py" "%W%\src" || exit /b 10
python -I "%~dp0patch_options.py" "%W%\src" || exit /b 9
python -I "%~dp0patch_seat.py" "%W%\src" || exit /b 11
python -I "%~dp0patch_p1pad.py" "%W%\src" || exit /b 12
python -I "%~dp0patch_platform.py" "%W%\src" || exit /b 13
python -I "%~dp0patch_firstrun.py" "%W%\src" || exit /b 14
python -I "%~dp0patch_pose.py" "%W%\src" || exit /b 15
python -I "%~dp0patch_weapons.py" "%W%\src" || exit /b 16
python -I "%~dp0patch_crosshair.py" "%W%\src" || exit /b 17
python -I "%~dp0patch_hud.py" "%W%\src" || exit /b 18
python -I "%~dp0patch_slowmo.py" "%W%\src" || exit /b 19
python -I "%~dp0patch_flashlight.py" "%W%\src" || exit /b 20
python -I "%~dp0patch_save.py" "%W%\src" || exit /b 21
python -I "%~dp0patch_campaign.py" "%W%\src" || exit /b 22
python -I "%~dp0gen_cmake.py" "%W%\src" "%B%" >nul || exit /b 6
call "%~dp0build.cmd" || exit /b 7
if not exist "%OUT%" mkdir "%OUT%"
for %%F in (GameClient.dll GameServer.dll ClientFx.fxd) do copy /y "%B%\bin\%%F" "%OUT%\%%F" >nul || exit /b 8
exit /b 0
