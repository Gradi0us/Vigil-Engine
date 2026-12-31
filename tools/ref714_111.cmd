@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
cl /nologo /O2 /W4 /WX /MT /EHsc /DR31_STRESS /DR39_REQUIRE_111 /utf-8 engine\guest\gpu183.cpp /Fo"%out%\ref714.obj" /Fe"%out%\ref714.exe" d3d11.lib dxgi.lib || exit /b 2
"%out%\ref714.exe" > "%out%\ref714.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref714.txt"
popd
exit /b %rc%
