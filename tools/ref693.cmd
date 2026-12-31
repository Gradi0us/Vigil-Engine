@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DGENERATE693 engine\guest\ref693.cpp /Fo"%out%\gen693.obj" /Fe"%out%\gen693.exe" d3dcompiler.lib || exit /b 2
"%out%\gen693.exe" > "%out%\shader693.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693.obj" /Fe"%out%\ref693.exe" d3d11.lib || exit /b 4
"%out%\ref693.exe" > "%out%\ref693.txt"
set "rc=%ERRORLEVEL%"
cl /nologo /O2 /W4 /WX /MT /EHsc /DTEST_SUBSET693 /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693subset.obj" /Fe"%out%\ref693subset.exe" d3d11.lib || exit /b 5
"%out%\ref693subset.exe" > "%out%\ref693subset.txt"
if errorlevel 1 exit /b 6
cl /nologo /DTEST_READ693 /O2 /W4 /WX /MT /EHsc /DGENERATE693 engine\guest\ref693.cpp /Fo"%out%\gen693read.obj" /Fe"%out%\gen693read.exe" d3dcompiler.lib || exit /b 2
"%out%\gen693read.exe" > "%out%\shader693read.h" || exit /b 3
cl /nologo /DTEST_READ693 /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693read.obj" /Fe"%out%\ref693read.exe" d3d11.lib || exit /b 4
"%out%\ref693read.exe" > "%out%\ref693read.txt"
if errorlevel 1 exit /b 7
cl /nologo /DTEST_GS693 /O2 /W4 /WX /MT /EHsc /DGENERATE693 engine\guest\ref693.cpp /Fo"%out%\gen693gs.obj" /Fe"%out%\gen693gs.exe" d3dcompiler.lib || exit /b 2
"%out%\gen693gs.exe" > "%out%\shader693gs.h" || exit /b 3
cl /nologo /DTEST_GS693 /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693gs.obj" /Fe"%out%\ref693gs.exe" d3d11.lib || exit /b 4
"%out%\ref693gs.exe" > "%out%\ref693gs.txt"
if errorlevel 1 exit /b 7
cl /nologo /DTEST_GS693 /DTEST_STRIP /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693strip.obj" /Fe"%out%\ref693strip.exe" d3d11.lib || exit /b 4
"%out%\ref693strip.exe" > "%out%\ref693strip.txt"
if errorlevel 1 exit /b 7
cl /nologo /DTEST_GS693 /DTEST_STRIP /DTEST_PID /O2 /W4 /WX /MT /EHsc /DGENERATE693 engine\guest\ref693.cpp /Fo"%out%\gen693pid.obj" /Fe"%out%\gen693pid.exe" d3dcompiler.lib || exit /b 2
"%out%\gen693pid.exe" > "%out%\shader693pid.h" || exit /b 3
cl /nologo /DTEST_GS693 /DTEST_STRIP /DTEST_PID /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693pid.obj" /Fe"%out%\ref693pid.exe" d3d11.lib || exit /b 4
"%out%\ref693pid.exe" > "%out%\ref693pid.txt"
if errorlevel 1 exit /b 7
cl /nologo /DTEST_ALL693 /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref693.cpp /Fo"%out%\ref693all.obj" /Fe"%out%\ref693all.exe" d3d11.lib || exit /b 8
"%out%\ref693all.exe" > "%out%\ref693all.txt"
if errorlevel 1 exit /b 9
type "%out%\ref693.txt"
popd
exit /b %rc%

