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
set RELEASE=0

rem  A shift loop, not `for %%A in (%*)`: FOR glob-expands a token like `T1.*`.
:argloop
if "%~1"=="" goto argdone
set A=%~1
set BUILD_ARGS=!BUILD_ARGS! !A!
if "!A!"=="--dist" set DIST=1
if "!A!"=="--release" set RELEASE=1
if not "!A!"=="--debug" if not "!A!"=="--release" if not "!A!"=="--dist" set RUN_ARGS=!RUN_ARGS! !A!
shift
goto argloop
:argdone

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
if %RELEASE% equ 1 set EXE=%ROOT%out\media-viewer-r.exe

if not exist "%EXE%" (
    echo test.bat: %EXE% does not exist - build failed
    exit /b 1
)

rem  Run inside out\ so a stray relative path lands in the build output, not the repo.
cd /d "%ROOT%out"

"%EXE%" --selftest %RUN_ARGS%
exit /b %errorlevel%
