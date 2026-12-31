@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref723.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE723 "%src%" /Fo"%out%\gen723.obj" /Fe"%out%\gen723.exe" d3dcompiler.lib || exit /b 2
"%out%\gen723.exe" > "%out%\shader723.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref723.obj" /Fe"%out%\ref723.exe" d3d11.lib || exit /b 4
"%out%\ref723.exe" > "%out%\ref723.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref723.txt"
exit /b %rc%
