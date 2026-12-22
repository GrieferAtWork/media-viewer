@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile shader-embed: turns src\app\gpu_shader.hlsl into the
rem embedded DXBC header src\app\gpu_shader_code.h.
rem
rem Outputs, per the project layout:
rem   tools\shader-embed\shader-embed.exe   the tool binary
rem   build\tools\shader-embed\*.obj        object files
rem ---------------------------------------------------------------------------

setlocal

set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\shader-embed
set OBJ=%ROOT%\build\tools\shader-embed

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /D_CRT_SECURE_NO_WARNINGS /Zi ^
   "%~dp0main.c" /Fo%OBJ%\ /Fe%BIN%\shader-embed.exe ^
   /link /DEBUG d3dcompiler.lib

if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\shader-embed.exe
exit /b 0
