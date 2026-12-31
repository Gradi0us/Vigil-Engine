@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref719.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE719 "%src%" /Fo"%out%\gen719.obj" /Fe"%out%\gen719.exe" d3dcompiler.lib || exit /b 2
"%out%\gen719.exe" > "%out%\shader719.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref719.obj" /Fe"%out%\ref719.exe" d3d11.lib || exit /b 4
"%out%\ref719.exe" > "%out%\ref719.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref719.txt"
exit /b %rc%
