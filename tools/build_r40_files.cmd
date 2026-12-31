@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Usage: build_r40_files.cmd NEW_DIRECTORY
if "%~1"=="" exit /b 2
if not "%~2"=="" exit /b 2
set "out=%~f1"
if exist "%out%" exit /b 2
set "src=%~dp0..\engine\guest\r40_files.c"
set "vs="
set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" exit /b 2
for /f "usebackq delims=" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
if not defined vs exit /b 2
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" x64 || exit /b 2
mkdir "%out%" || exit /b 2
pushd "%out%" || exit /b 2
cl /nologo /utf-8 /std:c11 /W4 /WX /O2 /GS- /Fe:r40_files_x64.exe "%src%" /link /Brepro /MACHINE:x64 /entry:entry /subsystem:console /nodefaultlib kernel32.lib ntdll.lib
set "result=%errorlevel%"
popd
exit /b %result%
