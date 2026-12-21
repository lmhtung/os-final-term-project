@echo off
setlocal
cd /d "%~dp0"
set "DEMO_PY=C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe"
if defined IDF_PYTHON_ENV_PATH if exist "%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" set "DEMO_PY=%IDF_PYTHON_ENV_PATH%\Scripts\python.exe"
if not exist "%DEMO_PY%" set "DEMO_PY=python"
echo Heap Lab - http://127.0.0.1:8765/ - Ctrl+C de dung
"%DEMO_PY%" -B tools\camera_demo.py --com COM7 --http-port 8765 --open
if errorlevel 1 (
  echo Hay dong may chu cu neu cong 8765 dang duoc su dung. Kiem tra Python cua ESP-IDF va pyserial.
  pause
  exit /b 1
)
