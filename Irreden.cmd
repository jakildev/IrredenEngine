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
if not exist "build\creations\launcher\IRLauncher.exe" (
    "%bash%" -c "ir-build --target IRLauncher"
    if errorlevel 1 goto failed
)
"%bash%" -c "ir-run IRLauncher --window-mode normal"
if errorlevel 1 goto failed
popd
exit /b 0

:failed
popd
pause
exit /b 1
