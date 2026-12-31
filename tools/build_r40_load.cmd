@echo off
setlocal EnableExtensions DisableDelayedExpansion
if "%~1"=="" exit /b 2
if not "%~2"=="" exit /b 2
set "out=%~f1"
if exist "%out%" exit /b 2
set "vs="
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "delims=" %%I in ('vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "vs=%%I"
if not defined vs exit /b 2
set "src=%~dp0..\engine\guest\r40_load.c"
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" x64 || exit /b 2
mkdir "%out%" || exit /b 2
pushd "%out%" || exit /b 2
set "cc=cl /nologo /utf-8 /std:c11 /W4 /WX /O2 /MT"
set "dll=/link /Brepro /NODEFAULTLIB /ENTRY:DllMain"
%cc% /LD /DR40_DLL /Fo"r40_plain.obj" /Fe"r40_plain.dll" "%src%" %dll%
if not errorlevel 1 %cc% /LD /DR40_DLL /DR40_TLS /Fo"r40_tls.obj" /Fe"r40_tls.dll" "%src%" /link /Brepro
if not errorlevel 1 %cc% /Fe"r40_load.exe" "%src%" /link /Brepro
set "result=%errorlevel%"
popd
exit /b %result%
