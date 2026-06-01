@echo off
setlocal enabledelayedexpansion

REM ============================================================
REM  BitDrop Unified Uninstaller
REM  Removes:
REM     - BitDropAccelerator service
REM     - BitDropService service (if installed)
REM     - Unified launcher (bitdrop)
REM     - Install directory
REM ============================================================

echo.
echo ================================================
echo   BitDrop Unified Uninstaller
echo ================================================
echo.

REM ------------------------------------------------------------
REM  Check admin rights
REM ------------------------------------------------------------
>nul 2>&1 net session
if %errorlevel% neq 0 (
    echo ERROR: Administrator privileges required.
    echo Right-click and "Run as administrator".
    exit /b 1
)

set INSTALL_DIR=C:\BitDropAccelerated
set LAUNCHER=%SystemRoot%\System32\bitdrop.bat

REM ------------------------------------------------------------
REM  Stop and uninstall BitDropAccelerator
REM ------------------------------------------------------------
echo Stopping BitDropAccelerator...
sc stop BitDropAccelerator >nul 2>&1

echo Uninstalling BitDropAccelerator...
sc delete BitDropAccelerator >nul 2>&1

REM ------------------------------------------------------------
REM  Stop and uninstall BitDropService (if present)
REM ------------------------------------------------------------
sc query BitDropService >nul 2>&1
if %errorlevel%==0 (
    echo Stopping BitDropService...
    sc stop BitDropService >nul 2>&1

    echo Uninstalling BitDropService...
    sc delete BitDropService >nul 2>&1
) else (
    echo BitDropService not installed — skipping.
)

REM ------------------------------------------------------------
REM  Remove launcher from PATH
REM ------------------------------------------------------------
if exist "%LAUNCHER%" (
    echo Removing launcher from PATH...
    del /F /Q "%LAUNCHER%" >nul
) else (
    echo Launcher not found — skipping.
)

REM ------------------------------------------------------------
REM  Remove install directory
REM ------------------------------------------------------------
if exist "%INSTALL_DIR%" (
    echo Removing install directory: %INSTALL_DIR%
    rmdir /S /Q "%INSTALL_DIR%"
) else (
    echo Install directory not found — skipping.
)

echo.
echo ================================================
echo   BitDrop uninstallation complete
echo ================================================
echo.

exit /b 0
