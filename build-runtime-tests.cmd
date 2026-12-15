@echo off
setlocal EnableExtensions
set "ERRORLEVEL="
cd /d "%~dp0" || exit /b 1
where cl.exe >nul 2>nul || (
  echo Open an x64 Visual Studio Native Tools Command Prompt, then rerun this script.
  exit /b 1
)
if not exist build mkdir build || exit /b 1
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /Fo:build\vi_guest_fs.obj /c src\vi_guest_fs.cpp || exit /b 1
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /Fo:build\test_guest_fs.obj /Fe:build\test_guest_fs.exe tests\test_guest_fs.cpp build\vi_guest_fs.obj || exit /b 1
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /Fo:build\test_guest_rect.obj /Fe:build\test_guest_rect.exe tests\test_guest_rect.cpp || exit /b 1
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /Fo:build\test_guest_input.obj /Fe:build\test_guest_input.exe tests\test_guest_input.cpp || exit /b 1
call build-worker.cmd || exit /b 1
echo [test] read-only guest filesystem
build\test_guest_fs.exe %*
if not "%errorlevel%"=="0" exit /b %errorlevel%
echo [test] synthetic rectangle decoder
build\test_guest_rect.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%
echo [test] keyboard focus reducer
build\test_guest_input.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%
echo [test] own worker normal exit
build\vi-worker.exe
if not "%errorlevel%"=="0" exit /b %errorlevel%
echo [test] own worker timeout
build\vi-worker.exe --check-timeout
exit /b %errorlevel%
