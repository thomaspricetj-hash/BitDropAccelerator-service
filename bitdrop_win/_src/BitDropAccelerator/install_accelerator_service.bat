@echo off
setlocal enabledelayedexpansion

REM ============================================================
REM  BitDropAccelerator Windows Service Installer
REM ============================================================

set SERVICE_NAME=BitDropAccelerator
set INSTALL_DIR=C:\BitDropAccelerated
set EXE_PATH=%INSTALL_DIR%\BitDropAccelerator.exe

echo Installing %SERVICE_NAME%...

REM ------------------------------------------------------------
REM  Check if service already exists
REM ------------------------------------------------------------
sc query "%SERVICE_NAME%" >nul 2>&1
if %errorlevel%==0 (
    echo Service already exists — updating binary path...
    sc config "%SERVICE_NAME%" binPath= "\"%EXE_PATH%\"" start= delayed-auto
    goto START_SERVICE
)

REM ------------------------------------------------------------
REM  Create new service
REM ------------------------------------------------------------
echo Creating new service...
sc create "%SERVICE_NAME%" binPath= "\"%EXE_PATH%\"" start= delayed-auto DisplayName= "BitDrop Accelerator Service"
sc description "%SERVICE_NAME%" "Monitors cold files and triggers compression worker."

:START_SERVICE
echo Starting service...
sc start "%SERVICE_NAME%" >nul 2>&1

echo.
echo %SERVICE_NAME% installation complete.
echo.

endlocal
exit /b 0
