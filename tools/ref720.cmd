@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref720.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE720 "%src%" /Fo"%out%\gen720.obj" /Fe"%out%\gen720.exe" d3dcompiler.lib || exit /b 2
"%out%\gen720.exe" > "%out%\shader720.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref720.obj" /Fe"%out%\ref720.exe" d3d11.lib || exit /b 4
"%out%\ref720.exe" > "%out%\ref720.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref720.txt"
exit /b %rc%
