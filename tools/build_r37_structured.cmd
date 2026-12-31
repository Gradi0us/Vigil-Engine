@echo off
setlocal
set "out=%~f1"
if "%~1"=="" exit /b 1
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE_R37_STRUCTURED engine\guest\r37_structured.cpp /Fo"%out%\gen37s.obj" /Fe"%out%\gen37s.exe" d3dcompiler.lib || exit /b 2
"%out%\gen37s.exe" > "%out%\r37_structured.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\r37_structured.cpp /Fo"%out%\r37_structured.obj" /Fe"%out%\r37_structured.exe" d3d11.lib || exit /b 4
popd
exit /b 0
