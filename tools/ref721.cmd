@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref721.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE721 "%src%" /Fo"%out%\gen721.obj" /Fe"%out%\gen721.exe" d3dcompiler.lib || exit /b 2
"%out%\gen721.exe" > "%out%\shader721.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref721.obj" /Fe"%out%\ref721.exe" d3d11.lib || exit /b 4
"%out%\ref721.exe" > "%out%\ref721.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref721.txt"
exit /b %rc%
