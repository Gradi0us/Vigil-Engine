@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DINSTANCES /DGENERATE707 engine\guest\ref707.cpp /Fo"%out%\gen710.obj" /Fe"%out%\gen710.exe" d3dcompiler.lib || exit /b 2
"%out%\gen710.exe" > "%out%\shader710.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DINSTANCES /I"%out%" engine\guest\ref707.cpp /Fo"%out%\ref710.obj" /Fe"%out%\ref710.exe" d3d11.lib || exit /b 4
"%out%\ref710.exe" > "%out%\ref710.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref710.txt"
popd
exit /b %rc%

