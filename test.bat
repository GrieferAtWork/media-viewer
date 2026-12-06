@echo off
setlocal enabledelayedexpansion

rem  test.bat - build, then run the app's own self-test suite.
rem  Pass --debug to build and run the /MTd debug binary, which validates the
rem  CRT heap on every allocation. Every other argument (--only, --phase,
rem  --verbose, ...) is handed to the self-test run.

set ROOT=%~dp0
set BUILD_ARGS=
set RUN_ARGS=

for %%A in (%*) do (
    set BUILD_ARGS=!BUILD_ARGS! %%A
    if not "%%A"=="--debug" set RUN_ARGS=!RUN_ARGS! %%A
)

cmd /c "%ROOT%build.bat" %BUILD_ARGS%
if errorlevel 1 (
    echo test.bat: build failed
    exit /b 1
)

set EXE=%ROOT%out\image-viewer.exe
for %%A in (%*) do if "%%A"=="--debug" set EXE=%ROOT%out\image-viewer-d.exe

if not exist "%EXE%" (
    echo test.bat: %EXE% does not exist - build failed
    exit /b 1
)

rem  Run inside out\ so any stray relative path a test writes lands in the
rem  build output directory (which build.bat regenerates) rather than the repo.
cd /d "%ROOT%out"

"%EXE%" --selftest %RUN_ARGS%
exit /b %errorlevel%
