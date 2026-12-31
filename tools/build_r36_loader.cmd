@echo off
setlocal EnableExtensions DisableDelayedExpansion
if "%~1"=="" exit /b 2
if not "%~2"=="" exit /b 2
set "out=%~f1"
if exist "%out%" exit /b 2
set "vs="
set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" exit /b 2
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "delims=" %%I in ('vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "vs=%%I"
if not defined vs exit /b 2
set "src=%~dp0..\engine\guest\r36_loader.c"
mkdir "%out%" || exit /b 2
call :build x64 || exit /b 1
call :build x86 || exit /b 1
exit /b 0

:build
setlocal
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" %1 || exit /b 2
mkdir "%out%\%1" || exit /b 1
pushd "%out%\%1" || exit /b 1
set "cc=cl /nologo /utf-8 /std:c11 /W4 /WX /O2 /MT"
%cc% /LD /DR36_DLL /Fo"r36_fixture.obj" /Fe"r36_fixture.dll" "%src%" /link /Brepro /MACHINE:%1
if not errorlevel 1 %cc% /Fe"r36_loader_%1.exe" "%src%" /link /Brepro /MACHINE:%1
set "result=%errorlevel%"
popd
exit /b %result%
