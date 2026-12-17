@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "bash=%ProgramFiles%\Git\bin\bash.exe"
if not exist "%bash%" set "bash=%LocalAppData%\Programs\Git\bin\bash.exe"
if not exist "%bash%" (
    echo Install Git for Windows to run Irreden.
    popd
    pause
    exit /b 1
)
set "PATH=%CD%\engine\tools\bin;%PATH%"
if /i "%~1"=="--install" (
    powershell.exe -NoProfile -File "%~dp0creations\launcher\install-shortcut.ps1"
    if errorlevel 1 goto failed
    popd
    exit /b 0
)
if /i "%~1"=="--offline" set "IRREDEN_OFFLINE=1"
"%bash%" creations/launcher/start-windows.sh
if errorlevel 1 goto failed
popd
exit /b 0

:failed
popd
pause
exit /b 1
