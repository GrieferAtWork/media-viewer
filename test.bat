@echo off
setlocal enabledelayedexpansion

rem  test.bat - build, then run the app's own self-test suite.
rem  Default: the debug binary (out\media-viewer-d.exe, /MTd), which validates the
rem  CRT heap on every allocation. Pass --release to test out\media-viewer-r.exe.
rem  --dist is refused: that binary is built without the self-test suite, so there
rem  is nothing to run. Every other argument (--only, --phase, --verbose, ...) is
rem  handed to the self-test run.

set ROOT=%~dp0
set BUILD_ARGS=
set RUN_ARGS=
set DIST=0

for %%A in (%*) do (
    set BUILD_ARGS=!BUILD_ARGS! %%A
    if "%%A"=="--dist" set DIST=1
    if not "%%A"=="--debug" if not "%%A"=="--release" if not "%%A"=="--dist" set RUN_ARGS=!RUN_ARGS! %%A
)

if %DIST% equ 1 (
    echo test.bat: --dist builds out\media-viewer.exe without the self-test suite,
    echo           so there is nothing to test. Use no flags - debug - or --release.
    exit /b 1
)

cmd /c "%ROOT%build.bat" %BUILD_ARGS%
if errorlevel 1 (
    echo test.bat: build failed
    exit /b 1
)

set EXE=%ROOT%out\media-viewer-d.exe
for %%A in (%*) do if "%%A"=="--release" set EXE=%ROOT%out\media-viewer-r.exe

if not exist "%EXE%" (
    echo test.bat: %EXE% does not exist - build failed
    exit /b 1
)

rem  Run inside out\ so any stray relative path a test writes lands in the
rem  build output directory (which build.bat regenerates) rather than the repo.
cd /d "%ROOT%out"

"%EXE%" --selftest %RUN_ARGS%
exit /b %errorlevel%
