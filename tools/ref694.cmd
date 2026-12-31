@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE694 engine\guest\ref694.cpp /Fo"%out%\gen694.obj" /Fe"%out%\gen694.exe" d3dcompiler.lib || exit /b 2
"%out%\gen694.exe" > "%out%\shader694.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref694.cpp /Fo"%out%\ref694.obj" /Fe"%out%\ref694.exe" d3d11.lib || exit /b 4
"%out%\ref694.exe" > "%out%\ref694.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref694.txt"
popd
exit /b %rc%

