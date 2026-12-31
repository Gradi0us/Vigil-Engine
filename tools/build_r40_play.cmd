@echo off
setlocal EnableExtensions DisableDelayedExpansion
if "%~1"=="" exit /b 2
if not "%~2"=="" exit /b 2
set "out=%~f1"
if exist "%out%" exit /b 2
set "vs="
set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" exit /b 2
for /f "usebackq delims=" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
if not defined vs exit /b 2
set "src=%~dp0..\engine\guest"
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" x64 || exit /b 2
mkdir "%out%" || exit /b 2
pushd "%out%" || exit /b 2
call :make
set "result=%errorlevel%"
popd
exit /b %result%

:make
for %%S in (vs ps) do (
    fxc /nologo /T %%S_5_0 /E %%S /Fh r40_play_%%S.h /Vn %%SBytes "%src%\r40_play.hlsl" || exit /b 1
)
cl /nologo /W4 /WX /O2 /GS- /I. "%src%\r40_play.cpp" /Fe:r40_play.exe /link /Brepro /entry:entry /nodefaultlib /subsystem:windows d3d11.lib kernel32.lib user32.lib || exit /b 1
exit /b 0
