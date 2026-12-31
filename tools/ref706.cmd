@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DSTEPS /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen706.obj" /Fe"%out%\gen706.exe" d3dcompiler.lib || exit /b 2
"%out%\gen706.exe" > "%out%\shader706.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DSTEPS /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref706.obj" /Fe"%out%\ref706.exe" d3d11.lib || exit /b 4
"%out%\ref706.exe" > "%out%\ref706.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref706.txt"
popd
exit /b %rc%
