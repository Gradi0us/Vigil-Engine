@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref717.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE717 "%src%" /Fo"%out%\gen717.obj" /Fe"%out%\gen717.exe" d3dcompiler.lib || exit /b 2
"%out%\gen717.exe" > "%out%\shader717.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref717.obj" /Fe"%out%\ref717.exe" d3d11.lib || exit /b 4
"%out%\ref717.exe" > "%out%\ref717.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref717.txt"
exit /b %rc%
