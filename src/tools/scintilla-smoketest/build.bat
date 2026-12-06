@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the Scintilla smoke test (plain C) with MSVC x64
rem
rem   build.bat
rem
rem Outputs, per the project layout:
rem   tools\scintilla-smoketest\scintilla-smoketest.exe   the tool binary
rem   build\tools\scintilla-smoketest\*.obj              object files
rem
rem src\external\scintilla\build.bat runs first if scintilla.lib is missing.
rem ---------------------------------------------------------------------------

rem Project root = three levels up from src\tools\scintilla-smoketest
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\scintilla-smoketest
set OBJ=%ROOT%\build\tools\scintilla-smoketest
set SCIINC=%ROOT%\src\external\scintilla\include
set SCILIB=%ROOT%\src\external\scintilla\lib\scintilla.lib

if not exist "%SCILIB%" (
    echo [build] scintilla static library
    call "%ROOT%\src\external\scintilla\build.bat"
    if errorlevel 1 (
        echo [error] scintilla build failed
        exit /b 1
    )
)

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat >nul
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /utf-8 /D_CRT_SECURE_NO_WARNINGS /Zi ^
   /I"%SCIINC%" /Fo"%OBJ%\scintilla_smoketest.obj" /Fd"%OBJ%\scintilla_smoketest.pdb" ^
   "%~dp0scintilla_smoketest.c" /Fe"%BIN%\scintilla-smoketest.exe" ^
   /link /DEBUG /INCREMENTAL:NO /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup ^
   "%SCILIB%" kernel32.lib user32.lib gdi32.lib imm32.lib ole32.lib oleaut32.lib advapi32.lib
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %BIN%\scintilla-smoketest.exe
exit /b 0
