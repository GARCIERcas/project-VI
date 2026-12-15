@echo off
setlocal EnableExtensions
set "ERRORLEVEL="
cd /d "%~dp0" || exit /b 1
where cl.exe >nul 2>nul || (
  echo Open an x64 Visual Studio Native Tools Command Prompt, then rerun this script.
  exit /b 1
)
if not exist build mkdir build || exit /b 1
cl /nologo /std:c++17 /W4 /WX /MT /LD /Fo:build\vi_lifecycle_fixture.obj tests\test_lifecycle_fixture.cpp /link /OUT:build\vi_lifecycle_fixture.dll /IMPLIB:build\vi_lifecycle_fixture.lib
if not "%errorlevel%"=="0" exit /b %errorlevel%
cl /nologo /std:c++17 /W4 /WX /wd4191 /MT /EHsc /Fo:build\test_lifecycle.obj /Fe:build\test_lifecycle.exe tests\test_lifecycle.cpp
if not "%errorlevel%"=="0" exit /b %errorlevel%
build\test_lifecycle.exe
exit /b %errorlevel%
