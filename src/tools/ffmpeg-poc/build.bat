@echo off
rem ---------------------------------------------------------------------------
rem build.bat - compile the POC (plain C) with the MSVC x64 toolchain
rem
rem   build.bat                     -> builds ffmpeg-poc.c, ffmpeg.c and audio.c
rem
rem Outputs, per the project layout:
rem   tools\ffmpeg-poc\ffmpeg-poc.exe   the tool binary
rem   build\tools\ffmpeg-poc\*.obj      object files
rem   tools\ffmpeg-poc\test.mp4         sample video (640x360, 25 fps, with an
rem                                     audio track), generated with the bundled
rem                                     ffmpeg.exe; skipped if it already exists
rem
rem The FFmpeg DLLs are NOT linked: they are LoadLibrary'ed at runtime from
rem src\external\FFmpeg\bin, and so is XAudio2 (xaudio2_9.dll) for audio output.
rem Only the headers are needed at compile time; the function-pointer typedefs
rem under src\external\FFmpeg\include-dyn are regenerated from those headers by
rem generate_ffmpeg_dyn.py. comctl32 is linked for the seek track bar.
rem ---------------------------------------------------------------------------

rem Project root = three levels up from src\tools\ffmpeg-poc
set ROOT=%~dp0..\..\..
for %%i in ("%ROOT%") do set ROOT=%%~fi
set BIN=%ROOT%\tools\ffmpeg-poc
set OBJ=%ROOT%\build\tools\ffmpeg-poc
set FFINCLUDE=%ROOT%\src\external\FFmpeg\include
set FFDYN=%ROOT%\src\external\FFmpeg\include-dyn
set FFBIN=%ROOT%\src\external\FFmpeg\bin

set SRC=%1

if not exist "%BIN%" mkdir "%BIN%"
if not exist "%OBJ%" mkdir "%OBJ%"

call "%ROOT%\vcvars.bat"
if errorlevel 1 (
    echo [error] vcvars64.bat failed
    exit /b 1
)

cl /nologo /W3 /TC /Zi /D_CRT_SECURE_NO_WARNINGS /I"%FFINCLUDE%" /c ^
   /Fo"%OBJ%\ffmpeg-poc.obj" "%~dp0ffmpeg-poc.c"
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)
cl /nologo /W3 /TC /Zi /D_CRT_SECURE_NO_WARNINGS /I"%FFINCLUDE%" /c ^
   /Fo"%OBJ%\ffmpeg.obj" "%~dp0ffmpeg.c"
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)
cl /nologo /W3 /TC /Zi /D_CRT_SECURE_NO_WARNINGS /I"%FFINCLUDE%" /c ^
   /Fo"%OBJ%\audio.obj" "%~dp0audio.c"
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

cl /nologo /Zi /Fd"%OBJ%\ffmpeg-poc.pdb" ^
   "%OBJ%\ffmpeg-poc.obj" "%OBJ%\ffmpeg.obj" "%OBJ%\audio.obj" ^
   /Fe"%BIN%\ffmpeg-poc.exe" ^
   /link /DEBUG user32.lib gdi32.lib kernel32.lib ole32.lib comctl32.lib
if errorlevel 1 (
    echo [error] compilation failed
    exit /b 1
)

rem Sample video for manual runs.
if not exist "%BIN%\test.mp4" (
    "%FFBIN%\ffmpeg.exe" -hide_banner -loglevel error -f lavfi -i testsrc=duration=10:size=640x360:rate=25 ^
        -f lavfi -i sine=frequency=440:duration=10 -shortest -y "%BIN%\test.mp4"
    if errorlevel 1 (
        echo [error] could not generate test.mp4
        exit /b 1
    )
    echo [ok] generated %BIN%\test.mp4
)

echo [ok] built %BIN%\ffmpeg-poc.exe
exit /b 0
