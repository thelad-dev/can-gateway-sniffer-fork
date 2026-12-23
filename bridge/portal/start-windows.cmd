@echo off
setlocal
title CAN-Portal
set "PATH=%USERPROFILE%\.local\bin;%PATH%"
where uv >nul 2>nul
if errorlevel 1 (
    echo Es fehlt das Programm uv. Es laedt Python und die Pakete des Portals.
    echo Es wird nur im Benutzerordner installiert, ohne Administratorrechte.
    choice /c JN /m "Jetzt von astral.sh laden"
    if errorlevel 2 exit /b 1
    set UV_NO_MODIFY_PATH=1
    powershell -NoProfile -ExecutionPolicy Bypass -Command "irm https://astral.sh/uv/0.13.13/install.ps1 | iex"
)
uv run --no-dev --locked --directory "%~dp0." can-portal serve --open
pause
