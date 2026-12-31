@echo off
setlocal EnableExtensions DisableDelayedExpansion
if "%~1"=="" goto usage
if not "%~2"=="" goto usage
set "out=%~f1"
if exist "%out%" (
    echo Output path already exists. Choose a new directory. 1>&2
    exit /b 2
)

set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" set "finder=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%finder%" goto missing
set "vs="
for /f "usebackq delims=" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
if not defined vs goto missing
set "setup=%vs%\VC\Auxiliary\Build\vcvarsall.bat"
if not exist "%setup%" goto missing

set "src=%~dp0..\engine\guest"
mkdir "%out%" || exit /b 1
pushd "%out%" || exit /b 1
call :build x64
if not errorlevel 1 call :build x86
set "result=%errorlevel%"
popd
exit /b %result%

:build
setlocal
call "%setup%" %1
if errorlevel 1 exit /b 1
for %%G in (cpu fs) do (
    cl /nologo /W4 /WX /O2 /MT /Fo"s17_%%G_%1.obj" /Fe"s17_%%G_%1.exe" "%src%\s17_%%G.c" /link /Brepro /MACHINE:%1
    if errorlevel 1 exit /b 1
)
cl /nologo /W4 /WX /O2 /MT /GS- /Fo"s17_media-%1.obj" /Fe"s17_media-%1.exe" "%src%\s17_media.c" kernel32.lib user32.lib winmm.lib /link /ENTRY:start /SUBSYSTEM:CONSOLE /NODEFAULTLIB /Brepro /MACHINE:%1
if errorlevel 1 exit /b 1
exit /b 0

:usage
echo Usage: %~nx0 ^<new-output-directory^> 1>&2
exit /b 2

:missing
echo Cannot find Visual Studio with MSVC x86 and x64 build tools via vswhere. 1>&2
exit /b 1
