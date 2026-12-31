@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE715 engine\guest\ref715.cpp /Fo"%out%\gen715.obj" /Fe"%out%\gen715.exe" d3dcompiler.lib || exit /b 2
"%out%\gen715.exe" > "%out%\shader715.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref715.cpp /Fo"%out%\ref715.obj" /Fe"%out%\ref715.exe" d3d11.lib || exit /b 4
"%out%\ref715.exe" > "%out%\ref715.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref715.txt"
popd
exit /b %rc%
