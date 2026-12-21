@echo off
chcp 65001 >nul
setlocal EnableExtensions

title [PLUG]-ing - Payload - PS5 PWA Server

set "APP_DIR=%~dp0"
if "%APP_DIR:~-1%"=="\" set "APP_DIR=%APP_DIR:~0,-1%"
cd /d "%APP_DIR%"

set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8"

echo ============================================================
echo   [PLUG]-ing - Payload  ^|  PS5 Payload PWA Launcher
echo ============================================================
echo   Folder: "%APP_DIR%"
echo.

where python >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Python was not found in PATH.
    echo Please install Python 3.10+ from https://www.python.org/downloads/
    echo and check "Add Python to PATH" during setup.
    echo.
    pause
    exit /b 1
)

python -c "import fastapi, uvicorn, pydantic, requests" >nul 2>nul
if errorlevel 1 (
    echo [SETUP] Installing required Python packages from requirements.txt...
    python -m pip install -r "%APP_DIR%\requirements.txt"
    if errorlevel 1 (
        echo.
        echo [ERROR] Failed to install dependencies from requirements.txt.
        pause
        exit /b 1
    )
    echo.
)

if not exist "%APP_DIR%\static\icons\icon-192.png" (
    echo [SETUP] Generating PWA icons...
    python "%APP_DIR%\tools\generate_icons.py"
    echo.
)

echo [START] Launching [PLUG]-ing - Payload on http://0.0.0.0:8080 ...
echo         Press Ctrl+C to stop the server.
echo.
python "%APP_DIR%\app.py"

if errorlevel 1 (
    echo.
    echo [ERROR] Server exited with an error.
    pause
)

endlocal
