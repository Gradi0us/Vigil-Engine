@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" exit /b 1
set "src=%~dp0..\engine\guest\ref725.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DGENERATE725 "%src%" /Fo"%out%\gen725.obj" /Fe"%out%\gen725.exe" d3dcompiler.lib || exit /b 2
"%out%\gen725.exe" > "%out%\shader725.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\ref725.obj" /Fe"%out%\ref725.exe" d3d11.lib || exit /b 4
"%out%\ref725.exe" > "%out%\ref725.txt" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\ref725.txt"
exit /b %rc%
