@echo off
setlocal
if "%~1"=="" exit /b 1
set "out=%~f1"
if not exist "%out%\." exit /b 1
set "src=%~dp0..\engine\guest\r37_adj.cpp"
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /DR37_ADJ_GENERATE "%src%" /Fo"%out%\r37_adj_gen.obj" /Fe"%out%\r37_adj_gen.exe" d3dcompiler.lib || exit /b 2
"%out%\r37_adj_gen.exe" > "%out%\r37_adj.h" || exit /b 3
cl /nologo /O2 /W4 /WX /MT /EHsc /utf-8 /I"%out%" "%src%" /Fo"%out%\r37_adj.obj" /Fe"%out%\r37_adj.exe" d3d11.lib || exit /b 4
"%out%\r37_adj.exe" > "%out%\r37_adj.log" 2>&1
set "rc=%ERRORLEVEL%"
type "%out%\r37_adj.log"
exit /b %rc%
