@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DPREFLIGHT /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen703.obj" /Fe"%out%\gen703.exe" d3dcompiler.lib || exit /b 2
"%out%\gen703.exe" > "%out%\shader703.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DPREFLIGHT /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref703.obj" /Fe"%out%\ref703.exe" d3d11.lib || exit /b 4
"%out%\ref703.exe" > "%out%\ref703.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref703.txt"
popd
exit /b %rc%
