@echo off
setlocal
if "%~1"=="" exit /b 1
pushd "%~dp0.."
set "out=%~f1"
cl /nologo /W4 /WX /O2 /utf-8 /MT /c /DSIMD655 /arch:AVX2 engine\guest\ref655.cpp /Fo"%out%\ref655avx.obj" || exit /b 2
cl /nologo /W4 /WX /O2 /utf-8 /MT engine\guest\ref655.cpp "%out%\ref655avx.obj" /Fo"%out%\ref655.obj" /Fe"%out%\ref655.exe" || exit /b 3
"%out%\ref655.exe" > "%out%\ref655.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref655.txt"
popd
exit /b %rc%
