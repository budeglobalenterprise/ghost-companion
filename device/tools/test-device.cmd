@echo off
setlocal
cd /d "%~dp0.."
if not exist build mkdir build
rem The JSON reader is the one the firmware uses.
set "CJSON=firmware\managed_components\espressif__cjson\cJSON"
if not exist "%CJSON%\cJSON.c" set "CJSON=%IDF_PATH%\components\json\cJSON"
if not exist "%CJSON%\cJSON.c" set "CJSON=..\build\cJSON"
if not exist "%CJSON%\cJSON.c" (
  echo cJSON not found. See the host setup in the project README.
  exit /b 1
)
if exist merge.py (
  python merge.py || exit /b 1
)
where cl.exe >nul 2>&1
if errorlevel 1 (
  set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
)
where cl.exe >nul 2>&1 || (
  echo Install Visual Studio Build Tools with Desktop development with C++ to run PC tests.
  exit /b 1
)
cl.exe /nologo /utf-8 /std:c++17 /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /FIintrin.h /D__builtin_bswap16=_byteswap_ushort /Ifirmware\main /I"%CJSON%" test\brain_test.cpp firmware\main\menu.cpp "%CJSON%\cJSON.c" /Fo:build\ /Fe:build\brain.exe /link /STACK:8388608
if errorlevel 1 exit /b 1
rem A failed assert gives a negative code, which "if errorlevel 1" does not see.
if exist voices\pack.bin (
  build\brain.exe voices\pack.bin || exit /b 1
) else (
  echo Note: voices\pack.bin not found; running pack-independent tests only.
  build\brain.exe || exit /b 1
)
cl.exe /nologo /utf-8 /std:c++17 /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /FIintrin.h /D__builtin_bswap16=_byteswap_ushort /Ifirmware\main test\preview.cpp firmware\main\face.cpp build\menu.obj /Fo:build\ /Fe:build\preview.exe
if errorlevel 1 exit /b 1
build\preview.exe build\faces.ppm || exit /b 1
