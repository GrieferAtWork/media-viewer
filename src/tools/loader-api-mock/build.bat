@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the loader-API mock (dummy animation decoder + dummy
rem consumer) so the proposed interface can be exercised before Phase 5.
rem
rem   build.bat
rem   build.bat debug      (RTC1 + static debug CRT + CRT leak report)
rem
rem Outputs:
rem   tools\loader-api-mock\loader-api-mock.exe    the mock binary
rem   tools\loader-api-mock\loader-api-mock-d.exe  debug build of the same
rem   build\tools\loader-api-mock\*.obj            object files
rem ---------------------------------------------------------------------------

set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\loader-api-mock
set OBJ=%ROOT%\build\tools\loader-api-mock
set SRC=%~dp0

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call D:\vs2022\ide\VC\Auxiliary\Build\vcvars64.bat
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

set FLAGS=/nologo /W3 /TC /O2 /Zi /D_CRT_SECURE_NO_WARNINGS
set EXE=%BIN%\loader-api-mock.exe
if /i "%1"=="debug" (
    set FLAGS=/nologo /W3 /TC /Od /Zi /RTC1 /MTd /D_DEBUG /D_CRT_SECURE_NO_WARNINGS
    set EXE=%BIN%\loader-api-mock-d.exe
)

cl %FLAGS% ^
   "%SRC%mini_image.c" "%SRC%mini_util.c" "%SRC%mock_loader.c" "%SRC%mock_consumer.c" ^
   /Fo"%OBJ%\\" /Fe"%EXE%" /link /DEBUG
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

echo [ok] built %EXE%
exit /b 0
