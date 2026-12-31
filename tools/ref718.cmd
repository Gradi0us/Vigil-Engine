@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref718.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE718 "%src%" /Fo"%out%\gen718.obj" /Fe"%out%\gen718.exe" d3dcompiler.lib || exit /b 2
"%out%\gen718.exe" > "%out%\shader718.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref718.obj" /Fe"%out%\ref718.exe" d3d11.lib || exit /b 4
"%out%\ref718.exe" > "%out%\ref718.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref718.txt"
exit /b %rc%
