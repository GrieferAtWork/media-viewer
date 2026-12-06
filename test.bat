@echo off
setlocal enabledelayedexpansion

rem  test.bat - build, then run the self-test suite.
rem  Default: the debug binary (out\media-viewer-d.exe); --release tests
rem  out\media-viewer-r.exe. --dist is refused - that build has no test suite.
rem  Other arguments (--only, --phase, --verbose, ...) go to the self-test run.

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

rem  Run inside out\ so a stray relative path lands in the build output, not the repo.
cd /d "%ROOT%out"

"%EXE%" --preload-ffmpeg-dlls

"%EXE%" --selftest %RUN_ARGS%
exit /b %errorlevel%
