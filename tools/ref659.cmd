@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE659 engine\guest\ref659.cpp /Fo"%out%\gen659.obj" /Fe"%out%\gen659.exe" d3dcompiler.lib || exit /b 2
"%out%\gen659.exe" > "%out%\shader659.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref659.cpp /Fo"%out%\ref659.obj" /Fe"%out%\ref659.exe" d3d11.lib || exit /b 4
"%out%\ref659.exe" > "%out%\ref659.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref659.txt"
popd
exit /b %rc%
