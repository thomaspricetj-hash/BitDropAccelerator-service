@echo off
setlocal enabledelayedexpansion

REM ---------------------------------------------------------
REM  BitDropAccelerator Worker Environment Setup
REM ---------------------------------------------------------
REM  Ensures:
REM    - Python is available
REM    - Worker directory exists
REM    - Log directory exists
REM    - Optional virtual environment creation
REM ---------------------------------------------------------

set WORKER_DIR=%~dp0
set LOG_DIR=C:\BitDropAccelerated
set PYTHON_EXE=python.exe
set USE_VENV=0
set VENV_DIR=%WORKER_DIR%venv

echo.
echo ================================================
echo   BitDropAccelerator Worker Environment Setup
echo ================================================
echo.

REM ---------------------------------------------------------
REM  Ensure log directory exists
REM ---------------------------------------------------------
if not exist "%LOG_DIR%" (
    echo Creating log directory: %LOG_DIR%
    mkdir "%LOG_DIR%"
)

REM ---------------------------------------------------------
REM  Check Python availability
REM ---------------------------------------------------------
echo Checking Python...
%PYTHON_EXE% --version >nul 2>&1
if errorlevel 1 (
    echo ERROR: Python not found in PATH.
    echo Install Python or update python_worker_path in config.
    exit /b 1
)

echo Python OK.

REM ---------------------------------------------------------
REM  Optional virtual environment
REM ---------------------------------------------------------
if "%USE_VENV%"=="1" (
    if not exist "%VENV_DIR%" (
        echo Creating virtual environment...
        %PYTHON_EXE% -m venv "%VENV_DIR%"
        if errorlevel 1 (
            echo ERROR: Failed to create virtual environment.
            exit /b 1
        )
    )

    echo Activating virtual environment...
    call "%VENV_DIR%\Scripts\activate.bat"
)

REM ---------------------------------------------------------
REM  Validate worker script
REM ---------------------------------------------------------
if not exist "%WORKER_DIR%accelerator_worker.py" (
    echo ERROR: accelerator_worker.py not found in %WORKER_DIR%
    exit /b 1
)

echo Worker script OK.

REM ---------------------------------------------------------
REM  Final confirmation
REM ---------------------------------------------------------
echo.
echo Worker environment setup complete.
exit /b 0
