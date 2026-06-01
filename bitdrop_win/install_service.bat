@echo off
setlocal enabledelayedexpansion

REM ---------------------------------------------------------
REM  BitDropAccelerator Windows Service Installer
REM ---------------------------------------------------------

set SERVICE_NAME=BitDropAccelerator
set SERVICE_DISPLAY_NAME="BitDrop Accelerator Service"
set SERVICE_DESC="Background optimizer for cold-file compression using BitDrop."
set SERVICE_EXE=%~dp0\x64\Release\BitDropAccelerator.exe

echo.
echo ================================================
echo   BitDropAccelerator Service Installer
echo ================================================
echo.

if "%1"=="" goto :help
if /I "%1"=="install" goto :install
if /I "%1"=="uninstall" goto :uninstall
if /I "%1"=="status" goto :status
goto :help

:install
echo Installing %SERVICE_NAME%...
echo Executable: %SERVICE_EXE%
echo.

sc stop %SERVICE_NAME% >nul 2>&1
sc delete %SERVICE_NAME% >nul 2>&1

sc create %SERVICE_NAME% ^
    binPath= "%SERVICE_EXE%" ^
    start= delayed-auto ^
    DisplayName= %SERVICE_DISPLAY_NAME%

sc description %SERVICE_NAME% %SERVICE_DESC%

echo.
echo Starting service...
sc start %SERVICE_NAME%

echo.
echo Installation complete.
goto :eof

:uninstall
echo Stopping and removing %SERVICE_NAME%...
sc stop %SERVICE_NAME%
sc delete %SERVICE_NAME%
echo.
echo Uninstall complete.
goto :eof

:status
echo Service status:
sc query %SERVICE_NAME%
goto :eof

:help
echo Usage:
echo   install_accelerator_service.bat install
echo   install_accelerator_service.bat uninstall
echo   install_accelerator_service.bat status
echo.
goto :eof
