@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DPREFLIGHT /DDYNAMIC /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen709.obj" /Fe"%out%\gen709.exe" d3dcompiler.lib || exit /b 2
"%out%\gen709.exe" > "%out%\shader709.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DPREFLIGHT /DDYNAMIC /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref709.obj" /Fe"%out%\ref709.exe" d3d11.lib || exit /b 4
"%out%\ref709.exe" > "%out%\ref709.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref709.txt"
popd
exit /b %rc%
