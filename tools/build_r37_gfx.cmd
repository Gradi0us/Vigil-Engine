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
set "flags=/nologo /utf-8 /W4 /O2 /MT /EHsc"
cl %flags% /WX /DR37_DXBC "%src%\r37_gfx.cpp" /Fe:gen_r37.exe d3dcompiler.lib || exit /b 1
"%out%\gen_r37.exe" > r37_shaders.h || exit /b 1
cl %flags% /WX /I. "%src%\r37_gfx.cpp" /Fe:r37_gfx.exe /link /Brepro d3d11.lib || exit /b 1
cl %flags% /DGENERATE_R32_GFX "%src%\r32_gfx.cpp" /Fe:gen_r32.exe d3dcompiler.lib || exit /b 1
"%out%\gen_r32.exe" > r32_shaders.h || exit /b 1
cl %flags% /I. "%src%\r32_gfx.cpp" /Fe:r32_gfx.exe /link /Brepro d3d11.lib || exit /b 1
cl %flags% "%src%\r32_opts.cpp" /Fe:r32_opts.exe /link /Brepro d3d11.lib || exit /b 1
cl %flags% "%src%\r32_vk.cpp" /Fe:r32_vk.exe /link /Brepro d3d11.lib uuid.lib || exit /b 1
exit /b 0
