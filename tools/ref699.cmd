@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE699 engine\guest\ref699.cpp /Fo"%out%\gen699.obj" /Fe"%out%\gen699.exe" d3dcompiler.lib || exit /b 2
"%out%\gen699.exe" > "%out%\shader699.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref699.cpp /Fo"%out%\ref699.obj" /Fe"%out%\ref699.exe" d3d11.lib || exit /b 4
"%out%\ref699.exe" > "%out%\ref699.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref699.txt"
popd
exit /b %rc%

