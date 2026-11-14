@echo off
setlocal

where cmake >nul 2>nul
if errorlevel 1 (
    echo cmake not on PATH. Install CMake and re-run.
    exit /b 1
)

set ROOT=%~dp0
set BUILD=%ROOT%build

if not exist "%BUILD%" mkdir "%BUILD%"

cmake -S "%ROOT%." -B "%BUILD%" -G "Visual Studio 17 2022" -A x64
if errorlevel 1 exit /b 1

cmake --build "%BUILD%" --config Release --parallel
if errorlevel 1 exit /b 1

echo.
echo built: %BUILD%\Release\claude.exe
