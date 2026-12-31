@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc engine\guest\ref713.cpp /Fo"%out%\ref713.obj" /Fe"%out%\ref713.exe" d3d11.lib || exit /b 2
"%out%\ref713.exe" > "%out%\ref713.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref713.txt"
popd
exit /b %rc%
