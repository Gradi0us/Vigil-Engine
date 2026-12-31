@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Usage: build_r34_io.cmd NEW_DIRECTORY. Requires MSVC x64 and Python 3.
if "%~1"=="" exit /b 2
if not "%~2"=="" exit /b 2
set "out=%~f1"
if exist "%out%" exit /b 2
set "vs="
set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" exit /b 2
for /f "usebackq delims=" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
if not defined vs exit /b 2
set "src=%~dp0..\engine\guest\r34_io.c"
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" x64 || exit /b 2
mkdir "%out%" || exit /b 2
pushd "%out%" || exit /b 2
call :build
set "result=%errorlevel%"
popd
exit /b %result%

:build
cl /nologo /utf-8 /std:c11 /W4 /WX /O2 /MT /Fe:r34_io_x64.exe "%src%" /link /Brepro /MACHINE:x64 || exit /b 1
python -I -c "with open('r34-test.bin', 'xb') as f: f.write(bytes((k*17+(k>>13)*7+11)&255 for k in range(8388731)))" || exit /b 1
exit /b 0
