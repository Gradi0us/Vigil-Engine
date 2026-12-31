@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DPREFLIGHT /DTRIPLE /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen708.obj" /Fe"%out%\gen708.exe" d3dcompiler.lib || exit /b 2
"%out%\gen708.exe" > "%out%\shader708.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DPREFLIGHT /DTRIPLE /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref708.obj" /Fe"%out%\ref708.exe" d3d11.lib || exit /b 4
"%out%\ref708.exe" > "%out%\ref708.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref708.txt"
popd
exit /b %rc%
