@echo off
setlocal enabledelayedexpansion

echo ============================================
echo   BitDrop Accelerator - Installer
echo ============================================
echo.

REM ------------------------------------------------------------
REM 1. Stop and delete existing service (if it exists)
REM ------------------------------------------------------------
sc.exe stop BitDropAccelerator >nul 2>&1
sc.exe delete BitDropAccelerator >nul 2>&1

REM ------------------------------------------------------------
REM 2. Create install directory
REM ------------------------------------------------------------
set INSTALL_DIR=C:\BitDropAccelerated
echo Creating install directory: %INSTALL_DIR%
rmdir /s /q "%INSTALL_DIR%" >nul 2>&1
mkdir "%INSTALL_DIR%"

REM ------------------------------------------------------------
REM 3. Copy EXE (correct path for your project)
REM ------------------------------------------------------------
set SRC_EXE=%~dp0_src\BitDropAccelerator\x64\Release\BitDropAccelerator.exe
echo Copying EXE from:
echo   %SRC_EXE%
echo.

if not exist "%SRC_EXE%" (
    echo ERROR: BitDropAccelerator.exe not found!
    echo Expected at: %SRC_EXE%
    echo Build the project in Release ^| x64 first.
    exit /b 1
)

copy "%SRC_EXE%" "%INSTALL_DIR%\" >nul
echo Copied BitDropAccelerator.exe

REM ------------------------------------------------------------
REM 4. Copy worker folder
REM ------------------------------------------------------------
if exist "%~dp0worker" (
    echo Copying worker folder...
    xcopy "%~dp0worker" "%INSTALL_DIR%\worker" /e /i /y >nul
)

REM ------------------------------------------------------------
REM 5. Install Windows service
REM ------------------------------------------------------------
echo Installing Windows service...
sc.exe create BitDropAccelerator binPath= "%INSTALL_DIR%\BitDropAccelerator.exe" start= auto
sc.exe description BitDropAccelerator "BitDrop Accelerator Service"

REM ------------------------------------------------------------
REM 6. Set recovery options (auto restart)
REM ------------------------------------------------------------
sc.exe failure BitDropAccelerator reset= 30 actions= restart/5000

REM ------------------------------------------------------------
REM 7. Start service
REM ------------------------------------------------------------
echo Starting service...
sc.exe start BitDropAccelerator

echo.
echo ============================================
echo   Installation complete!
echo   Service should now be RUNNING.
echo ============================================
echo.

endlocal
exit /b 0



