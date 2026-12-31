@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc engine\guest\ref692.cpp /Fo"%out%\ref692.obj" /Fe"%out%\ref692.exe" d3d11.lib || exit /b 2
"%out%\ref692.exe" > "%out%\ref692.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref692.txt"
popd
exit /b %rc%
