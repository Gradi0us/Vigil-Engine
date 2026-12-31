@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE711 engine\guest\ref711.cpp /Fo"%out%\gen711.obj" /Fe"%out%\gen711.exe" d3dcompiler.lib || exit /b 2
"%out%\gen711.exe" > "%out%\shader711.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref711.cpp /Fo"%out%\ref711.obj" /Fe"%out%\ref711.exe" d3d11.lib || exit /b 4
"%out%\ref711.exe" > "%out%\ref711.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref711.txt"
popd
exit /b %rc%

