@echo off
setlocal
cd /d "%~dp0" || exit /b 1
where cl.exe >nul 2>nul || (
  echo Open an x64 Visual Studio Native Tools Command Prompt, then rerun this script.
  exit /b 1
)
where cargo.exe >nul 2>nul || (
  echo Cargo was not found. Install Rust with rustup.
  exit /b 1
)
cargo +1.98.1 --version || (
  echo Rust toolchain 1.98.1 is required. Install it with rustup.
  exit /b 1
)
if not exist build mkdir build || exit /b 1
cargo +1.98.1 test --locked --target-dir build\rust --manifest-path vendor\larp\Cargo.toml -p vi-bind -p vi-hle || exit /b 1
cargo +1.98.1 build --locked --target-dir build\rust --manifest-path vendor\larp\Cargo.toml -p vi-bind --example windows_fixture || exit /b 1
cl.exe /nologo /W4 /WX /O2 /MT /LD /Fo:build\vi_binding_fixture.obj /Fe:build\rust\debug\examples\vi-binding-fixture.dll tests\vi_binding_fixture.c /link /MACHINE:X64 /IMPLIB:build\vi-binding-fixture.lib || exit /b 1
cl.exe /nologo /W4 /WX /O2 /MT /Fo:build\vi_binding_consumer.obj /Fe:build\rust\debug\examples\vi-binding-consumer.exe tests\vi_binding_consumer.c build\vi-binding-fixture.lib /link /MACHINE:X64 || exit /b 1
build\rust\debug\examples\windows_fixture.exe
exit /b %errorlevel%
