@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DWIDE /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen701.obj" /Fe"%out%\gen701.exe" d3dcompiler.lib || exit /b 2
"%out%\gen701.exe" > "%out%\shader701.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DWIDE /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref701.obj" /Fe"%out%\ref701.exe" d3d11.lib || exit /b 4
"%out%\ref701.exe" > "%out%\ref701.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref701.txt"
popd
exit /b %rc%
