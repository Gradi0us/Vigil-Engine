@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref724.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE724 "%src%" /Fo"%out%\gen724.obj" /Fe"%out%\gen724.exe" d3dcompiler.lib || exit /b 2
"%out%\gen724.exe" > "%out%\shader724.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref724.obj" /Fe"%out%\ref724.exe" d3d11.lib || exit /b 4
"%out%\ref724.exe" > "%out%\ref724.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref724.txt"
exit /b %rc%
