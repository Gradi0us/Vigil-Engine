@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen700.obj" /Fe"%out%\gen700.exe" d3dcompiler.lib || exit /b 2
"%out%\gen700.exe" > "%out%\shader700.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref700.obj" /Fe"%out%\ref700.exe" d3d11.lib || exit /b 4
"%out%\ref700.exe" > "%out%\ref700.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref700.txt"
popd
exit /b %rc%

