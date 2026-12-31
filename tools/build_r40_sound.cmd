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
set "src=%~dp0..\engine\guest\r40_sound.cpp"
mkdir "%out%" || exit /b 2
call :build x64 || exit /b 1
call :build x86 || exit /b 1
exit /b 0

:build
setlocal
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" %1 || exit /b 2
mkdir "%out%\%1" || exit /b 1
pushd "%out%\%1" || exit /b 1
cl /nologo /utf-8 /std:c++17 /EHsc /W4 /WX /O2 /MT /Fe"r40_sound_%1.exe" "%src%" /link /Brepro /MACHINE:%1
set "result=%errorlevel%"
popd
exit /b %result%
