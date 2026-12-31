@echo off
setlocal
pushd "%~dp0"
call :update %*
set "result=%errorlevel%"
popd
if not "%result%"=="0" echo Ghost Companion update failed. See the message above.
if "%~1"=="" pause
exit /b %result%

:update
if not defined IDF_TOOLS_PATH set "IDF_TOOLS_PATH=C:\Espressif"
if not defined IDF_PATH for /d %%D in ("%IDF_TOOLS_PATH%\frameworks\esp-idf-v5.5*") do set "IDF_PATH=%%~fD"
if not exist "%IDF_PATH%\export.bat" (
    echo Could not find ESP-IDF 5.5. Install the Windows ESP-IDF tools first.
    exit /b 1
)
call "%IDF_PATH%\export.bat" || exit /b 1
set "IDF_TARGET=esp32s3"
if "%~1"=="" (
    python -u tools\update.py --watch-clock
    exit /b
)
python -u tools\update.py %*
exit /b %errorlevel%
