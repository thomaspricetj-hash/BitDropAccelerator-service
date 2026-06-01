@echo off
setlocal enabledelayedexpansion

REM ============================================================
REM  BitDrop Unified Launcher
REM  Controls both:
REM     - BitDropAccelerator (cold-file compression service)
REM     - BitDropService     (core BitDrop engine)
REM
REM  Usage:
REM     bitdrop accelerator install
REM     bitdrop accelerator start
REM     bitdrop accelerator stop
REM     bitdrop accelerator uninstall
REM
REM     bitdrop service install
REM     bitdrop service start
REM     bitdrop service stop
REM     bitdrop service uninstall
REM ============================================================

set ACTION=%2%
set TARGET=%1%

if "%TARGET%"=="" goto HELP
if "%ACTION%"=="" goto HELP

REM ============================================================
REM  SERVICE NAME MAPPING
REM ============================================================
if /I "%TARGET%"=="accelerator" (
    set SVC_NAME=BitDropAccelerator
    set INSTALLER=install_service.bat
    set UNINSTALLER=uninstall_service.bat
)

if /I "%TARGET%"=="service" (
    set SVC_NAME=BitDropService
    set INSTALLER=install_service.bat
    set UNINSTALLER=uninstall_service.bat
)

if "%SVC_NAME%"=="" (
    echo Unknown target: %TARGET%
    goto HELP
)

REM ============================================================
REM  ACTION HANDLING
REM ============================================================

if /I "%ACTION%"=="install" (
    echo Installing %SVC_NAME%...
    call "%INSTALLER%" %SVC_NAME%
    goto END
)

if /I "%ACTION%"=="uninstall" (
    echo Uninstalling %SVC_NAME%...
    call "%UNINSTALLER%" %SVC_NAME%
    goto END
)

if /I "%ACTION%"=="start" (
    echo Starting %SVC_NAME%...
    sc start "%SVC_NAME%"
    goto END
)

if /I "%ACTION%"=="stop" (
    echo Stopping %SVC_NAME%...
    sc stop "%SVC_NAME%"
    goto END
)

if /I "%ACTION%"=="status" (
    echo Status for %SVC_NAME%:
    sc query "%SVC_NAME%"
    goto END
)

goto HELP

REM ============================================================
REM  HELP
REM ============================================================
:HELP
echo.
echo BitDrop Unified Launcher
echo ------------------------
echo Usage:
echo   bitdrop accelerator install
echo   bitdrop accelerator start
echo   bitdrop accelerator stop
echo   bitdrop accelerator uninstall
echo.
echo   bitdrop service install
echo   bitdrop service start
echo   bitdrop service stop
echo   bitdrop service uninstall
echo.
goto END

:END
endlocal
exit /b 0
