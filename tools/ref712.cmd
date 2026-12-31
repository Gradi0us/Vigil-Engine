@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE712 engine\guest\ref712.cpp /Fo"%out%\gen712.obj" /Fe"%out%\gen712.exe" d3dcompiler.lib || exit /b 2
"%out%\gen712.exe" > "%out%\shader712.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref712.cpp /Fo"%out%\ref712.obj" /Fe"%out%\ref712.exe" d3d11.lib || exit /b 4
"%out%\ref712.exe" > "%out%\ref712.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref712.txt"
popd
exit /b %rc%
