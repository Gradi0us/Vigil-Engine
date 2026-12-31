@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen702.obj" /Fe"%out%\gen702.exe" d3dcompiler.lib || exit /b 2
"%out%\gen702.exe" > "%out%\shader702.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DRETURNS /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref702.obj" /Fe"%out%\ref702.exe" d3d11.lib || exit /b 4
"%out%\ref702.exe" > "%out%\ref702.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref702.txt"
popd
exit /b %rc%
