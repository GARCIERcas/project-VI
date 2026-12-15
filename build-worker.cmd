@echo off
setlocal
cd /d "%~dp0" || exit /b 1
where cl.exe >nul 2>nul || (
  echo Open an x64 Visual Studio Native Tools Command Prompt, then rerun this script.
  exit /b 1
)
if not exist build mkdir build || exit /b 1
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /Fo:build\vi_worker.obj /Fe:build\vi-worker.exe src\vi_worker.cpp /link /MACHINE:X64
exit /b %errorlevel%
