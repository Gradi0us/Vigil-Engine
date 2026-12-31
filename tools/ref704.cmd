@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DMANY=10 /DGENERATE700 engine\guest\ref700.cpp /Fo"%out%\gen704.obj" /Fe"%out%\gen704.exe" d3dcompiler.lib || exit /b 2
"%out%\gen704.exe" > "%out%\shader704.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /DMANY=10 /I"%out%" engine\guest\ref700.cpp /Fo"%out%\ref704.obj" /Fe"%out%\ref704.exe" d3d11.lib || exit /b 4
"%out%\ref704.exe" > "%out%\ref704.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref704.txt"
popd
exit /b %rc%
