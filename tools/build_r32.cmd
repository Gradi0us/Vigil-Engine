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
for /f "usebackq delims=" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
if not defined vs exit /b 2
set "src=%~dp0..\engine\guest"
mkdir "%out%" || exit /b 2
pushd "%out%" || exit /b 2
call :build x64
if not errorlevel 1 call :build x86
set "result=%errorlevel%"
popd
exit /b %result%

:build
setlocal
call "%vs%\VC\Auxiliary\Build\vcvarsall.bat" %1 || exit /b 2
for %%G in (cpu proc reg fs scm sync window pad sound com) do (
    cl /nologo /utf-8 /std:c11 /W4 /O2 /MT /Fo"r32_%%G_%1.obj" /Fe"r32_%%G_%1.exe" "%src%\r32_%%G.c" /link /Brepro /MACHINE:%1 advapi32.lib user32.lib dinput8.lib dxguid.lib winmm.lib dsound.lib ole32.lib uuid.lib shell32.lib || exit /b 1
)
if "%1"=="x86" exit /b 0
cl /nologo /utf-8 /W4 /O2 /MT /LD /DR32_DLL "%src%\r32_pe.c" /Fe:r32_plugin.dll /link /Brepro || exit /b 1
cl /nologo /utf-8 /W4 /O2 /MT /DR32_EXE "%src%\r32_pe.c" /Fe:r32_helper.exe /link /Brepro /BASE:0x1C0000000 || exit /b 1
cl /nologo /utf-8 /W4 /O2 /MT "%src%\r32_pe.c" /Fe:r32_pe.exe /link /Brepro || exit /b 1
cl /nologo /utf-8 /W4 /O2 /MT /DGENERATE_R32_GFX "%src%\r32_gfx.cpp" /Fe:gen_gfx.exe d3dcompiler.lib || exit /b 1
"%out%\gen_gfx.exe" > r32_shaders.h || exit /b 1
cl /nologo /utf-8 /W4 /O2 /MT /I. "%src%\r32_gfx.cpp" /Fe:r32_gfx.exe /link /Brepro d3d11.lib || exit /b 1
for %%G in (dxgi opts) do (
    cl /nologo /utf-8 /W4 /O2 /MT /EHsc "%src%\r32_%%G.cpp" /Fe:r32_%%G.exe /link /Brepro d3d11.lib user32.lib dxgi.lib dxguid.lib || exit /b 1
)
cl /nologo /utf-8 /W4 /O2 /MT "%src%\r32_vk.cpp" /Fe:r32_vk.exe /link /Brepro d3d11.lib uuid.lib || exit /b 1
exit /b 0
