@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref722.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE722 "%src%" /Fo"%out%\gen722.obj" /Fe"%out%\gen722.exe" d3dcompiler.lib || exit /b 2
"%out%\gen722.exe" > "%out%\shader722.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref722.obj" /Fe"%out%\ref722.exe" d3d11.lib || exit /b 4
"%out%\ref722.exe" > "%out%\ref722.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref722.txt"
exit /b %rc%
