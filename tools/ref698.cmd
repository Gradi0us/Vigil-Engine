@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE698 engine\guest\ref698.cpp /Fo"%out%\gen698.obj" /Fe"%out%\gen698.exe" d3dcompiler.lib || exit /b 2
"%out%\gen698.exe" > "%out%\shader698.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref698.cpp /Fo"%out%\ref698.obj" /Fe"%out%\ref698.exe" d3d11.lib || exit /b 4
"%out%\ref698.exe" > "%out%\ref698.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref698.txt"
popd
exit /b %rc%

