@echo off
setlocal
cd /d "%~dp0" || exit /b 1
where cl >nul 2>nul || (
    echo Use the x64 Native Tools Command Prompt for Visual Studio.
    exit /b 1
)
if not exist build mkdir build || exit /b 1
cl /nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /Fo:build\vi_demo.obj /Fe:build\vi-demo.exe src\vi_demo.cpp /link d3d12.lib dxgi.lib user32.lib d3dcompiler.lib
exit /b %errorlevel%
