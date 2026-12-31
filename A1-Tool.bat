@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"

echo ================================================================
echo   Sony Alpha 1 [ILCE-1 Gen-1, 4.00] All-in-One Plugin [V2.60]
echo   Pre-Capture / AI AF / FL2-3 / 3rd-Party Burst / BULB / Sound
echo ================================================================
echo.

where python >nul 2>&1
if errorlevel 1 goto :no_python

python -c "import usb.core, libusb_package, Cryptodome" >nul 2>&1
if errorlevel 1 goto :install_deps
goto :run_tool

:no_python
echo [ERROR] Python 3.9+ not found in PATH.
echo         Please install Python 3.9+ from https://www.python.org/downloads/
echo         Make sure to check "Add Python to PATH" during installation.
echo.
pause
exit /b 1

:install_deps
echo [INFO] Installing required Python USB dependencies: pyusb, libusb-package, pycryptodomex ...
python -m pip install -r requirements.txt
if errorlevel 1 goto :pip_failed
echo.
goto :run_tool

:pip_failed
echo.
echo [ERROR] Failed to install dependencies. Please run manually:
echo         python -m pip install -r requirements.txt
pause
exit /b 1

:run_tool
python -B tools\a1_manager.py %*
set "EXIT_CODE=%ERRORLEVEL%"
echo.
if not "%~1"=="" exit /b %EXIT_CODE%
pause
exit /b %EXIT_CODE%
