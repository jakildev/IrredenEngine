@echo off
setlocal
pushd "%~dp0" || exit /b 1
if /i "%~1"=="--install" goto install
set "bash=%ProgramFiles%\Git\bin\bash.exe"
if not exist "%bash%" set "bash=%LocalAppData%\Programs\Git\bin\bash.exe"
if not exist "%bash%" (
    echo Install Git for Windows to run Irreden.
    set "code=1"
    goto failed
)
set "PATH=%CD%\engine\tools\bin;%PATH%"
if /i "%~1"=="--offline" set "IRREDEN_OFFLINE=1"
"%bash%" creations/launcher/start-windows.sh
goto finished

:install
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0creations\launcher\install-shortcut.ps1"

:finished
rem "if errorlevel 1" is false for a negative code such as a missing DLL.
set "code=%errorlevel%"
if "%code%"=="0" (
    popd
    exit /b 0
)

:failed
popd
rem The windowed starter shows the failure itself and sets IRREDEN_NO_PAUSE.
if not defined IRREDEN_NO_PAUSE pause
exit /b %code%
