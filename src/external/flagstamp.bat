@echo off
rem ---------------------------------------------------------------------------
rem flagstamp.bat - invalidate an object directory when its compile flags change
rem
rem   Usage: call src\external\flagstamp.bat <objdir> <flags>
rem
rem Object directories are only rebuilt when a source or header is newer than
rem the object, so a change in the flags themselves would otherwise go unnoticed.
rem The flags are recorded in <objdir>\buildflags.txt; a mismatch wipes the
rem directory.
rem ---------------------------------------------------------------------------
setlocal enabledelayedexpansion

set OBJDIR=%~1
set NEWFLAGS=%~2
set STAMP=%OBJDIR%\buildflags.txt

set OLDFLAGS=
if exist "%STAMP%" for /f "usebackq delims=" %%A in ("%STAMP%") do set OLDFLAGS=%%A

rem Only the flag tokens matter; a leading or trailing space is not a change.
set OLDKEY=!OLDFLAGS: =!
set NEWKEY=!NEWFLAGS: =!
if "!OLDKEY!" neq "!NEWKEY!" (
    echo [clean] compile flags changed for %OBJDIR%
    rd /s /q "%OBJDIR%"
    if not exist "%OBJDIR%" mkdir "%OBJDIR%"
)
echo !NEWFLAGS! > "%STAMP%"
exit /b 0
