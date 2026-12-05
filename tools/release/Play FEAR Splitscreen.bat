@echo off
rem ======================================================================
rem  FEAR Splitscreen launcher.
rem  This is a plain text file: open it in Notepad to read every line.
rem
rem  It must sit in your F.E.A.R. folder, next to FEAR.exe. It:
rem   1. makes SplitScreen.archcfg (the game's own Default.archcfg plus
rem      the SplitScreen folder) if it isn't there yet,
rem   2. makes steam_appid.txt (21090, F.E.A.R.'s Steam ID) if it isn't
rem      there yet, so the game can start without the Steam Play button,
rem   3. starts F.E.A.R. with the mod. Splitscreen saves and settings go to
rem      Documents\FEAR-Splitscreen, apart from your normal saves.
rem  Nothing else on your PC is touched.
rem ======================================================================
setlocal
cd /d "%~dp0"

if not exist "FEAR.exe" (
    echo This file has to be in your F.E.A.R. folder, next to FEAR.exe.
    echo Extract the whole zip into that folder, then run it from there.
    pause
    exit /b 1
)
if not exist "SplitScreen\GameClient.dll" (
    echo The SplitScreen folder is missing.
    echo Extract the whole zip into your F.E.A.R. folder, then try again.
    pause
    exit /b 1
)

if not exist "SplitScreen.archcfg" (
    for /f "usebackq delims=" %%L in ("Default.archcfg") do >>"SplitScreen.archcfg" echo %%L
    >>"SplitScreen.archcfg" echo SplitScreen
)

if not exist "steam_appid.txt" (
    <nul >"steam_appid.txt" set /p "=21090"
)

rem Your Documents folder, wherever Windows keeps it (OneDrive included).
set "DOCS=%USERPROFILE%\Documents"
for /f "tokens=2,*" %%A in ('reg query "HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders" /v Personal 2^>nul ^| find "Personal"') do set "DOCS=%%B"
set "SAVES=%DOCS%\FEAR-Splitscreen"
if not exist "%SAVES%" mkdir "%SAVES%"

start "" "%~dp0FEAR.exe" -userdirectory "%SAVES%" -archcfg SplitScreen.archcfg +windowed 1 %*
