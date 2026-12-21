@echo off
chcp 65001 >nul
setlocal EnableExtensions

set "PS5_DIR=%~dp0"
if "%PS5_DIR:~-1%"=="\" set "PS5_DIR=%PS5_DIR:~0,-1%"
cd /d "%PS5_DIR%"

set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8"

echo ============================================================
echo   Building [PLUG]-ing - Payload.elf (Standalone PS5 Payload)
echo ============================================================
python "%PS5_DIR%\tools\build_elf.py"
if errorlevel 1 (
    echo.
    echo [ERROR] Build failed.
    pause
    exit /b 1
)
echo.
pause
endlocal
