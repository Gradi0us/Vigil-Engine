@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DMANY=28 /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen705.obj" /Fe"%out%\gen705.exe" d3dcompiler.lib || exit /b 2
"%out%\gen705.exe" > "%out%\shader705.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DMANY=28 /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref705.obj" /Fe"%out%\ref705.exe" d3d11.lib || exit /b 4
"%out%\ref705.exe" > "%out%\ref705.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref705.txt"
popd
exit /b %rc%
