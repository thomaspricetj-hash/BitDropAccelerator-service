@echo off
setlocal enabledelayedexpansion

REM ---------------------------------------------------------
REM  BitDropAccelerator Service Control Script
REM ---------------------------------------------------------

set SERVICE_NAME=BitDropAccelerator
set LOG_PATH=C:\BitDropAccelerated\accelerator.log

echo.
echo ================================================
echo   BitDropAccelerator Service Control
echo ================================================
echo.

if "%1"=="" goto :help
if /I "%1"=="start" goto :start
if /I "%1"=="stop" goto :stop
if /I "%1"=="restart" goto :restart
if /I "%1"=="status" goto :status
if /I "%1"=="tail" goto :tail
goto :help

:start
echo Starting %SERVICE_NAME%...
sc start %SERVICE_NAME%
goto :eof

:stop
echo Stopping %SERVICE_NAME%...
sc stop %SERVICE_NAME%
goto :eof

:restart
echo Restarting %SERVICE_NAME%...
sc stop %SERVICE_NAME% >nul 2>&1
timeout /t 2 >nul
sc start %SERVICE_NAME%
goto :eof

:status
echo Service status:
sc query %SERVICE_NAME%
goto :eof

:tail
echo Tailing log: %LOG_PATH%
echo Press CTRL+C to exit.
echo.
powershell -command "Get-Content -Path '%LOG_PATH%' -Wait -Tail 20"
goto :eof

:help
echo Usage:
echo   control_accelerator_service.bat start
echo   control_accelerator_service.bat stop
echo   control_accelerator_service.bat restart
echo   control_accelerator_service.bat status
echo   control_accelerator_service.bat tail
echo.
goto :eof
