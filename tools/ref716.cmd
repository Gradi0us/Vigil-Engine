@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\ref716.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 "%src%" /Fo"%out%\ref716.obj" /Fe"%out%\ref716.exe" d3d11.lib || exit /b 2
"%out%\ref716.exe" > "%out%\ref716.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref716.txt"
exit /b %rc%
