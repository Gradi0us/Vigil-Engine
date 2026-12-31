@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE707 engine\guest\ref707.cpp /Fo"%out%\gen707.obj" /Fe"%out%\gen707.exe" d3dcompiler.lib || exit /b 2
"%out%\gen707.exe" > "%out%\shader707.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref707.cpp /Fo"%out%\ref707.obj" /Fe"%out%\ref707.exe" d3d11.lib || exit /b 4
"%out%\ref707.exe" > "%out%\ref707.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref707.txt"
popd
exit /b %rc%

