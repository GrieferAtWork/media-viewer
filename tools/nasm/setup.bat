@echo off
rem ---------------------------------------------------------------------------
rem setup.bat - produce tools\nasm\nasm.exe from tools\nasm\nasm.zip
rem
rem The NASM binary ships as a zip; the exe is not checked in. This unpacks it
rem into the same directory and is a no-op when the exe already exists.
rem ---------------------------------------------------------------------------

setlocal

set DIR=%~dp0
for %%i in ("%DIR%") do set DIR=%%~fi

if exist "%DIR%nasm.exe" (
    echo [skip] %DIR%nasm.exe already present
    exit /b 0
)

powershell -NoProfile -Command "Expand-Archive -LiteralPath '%DIR%nasm.zip' -DestinationPath '%DIR%' -Force"
if errorlevel 1 (
    echo [error] unpacking %DIR%nasm.zip failed
    exit /b 1
)

if not exist "%DIR%nasm.exe" (
    echo [error] nasm.exe missing after unpacking %DIR%nasm.zip
    exit /b 1
)

echo [ok] %DIR%nasm.exe
exit /b 0
