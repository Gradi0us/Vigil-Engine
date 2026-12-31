@echo off
setlocal
set "out=%~f1"
if not exist "%out%\." exit /b 1
pushd "%~dp0.."
rem Optional second argument selects the replay signature (attr, multi or packed).
set "variant="
set "suffix="
set "shader=shader671"
if /i "%~2"=="attr" (
    set "variant=/DVIGIL_TEST_ATTRIBUTE"
    set "suffix=attr"
    set "shader=shader_attr"
)
if /i "%~2"=="multi" (
    set "variant=/DVIGIL_TEST_MULTI"
    set "suffix=multi"
    set "shader=shader_multi"
)
if /i "%~2"=="packed" (
    set "variant=/DVIGIL_TEST_PACKED"
    set "suffix=packed"
    set "shader=shader_packed"
)
if not "%~2"=="" if not defined variant exit /b 5
cl /nologo %variant% /O2 /W4 /WX /MT /EHsc /DGENERATE671 engine\guest\ref671.cpp /Fo"%out%\gen671%suffix%.obj" /Fe"%out%\gen671%suffix%.exe" d3dcompiler.lib || exit /b 2
"%out%\gen671%suffix%.exe" > "%out%\%shader%.h" || exit /b 3
cl /nologo %variant% /O2 /W4 /WX /MT /EHsc /I"%out%" engine\guest\ref671.cpp /Fo"%out%\ref671%suffix%.obj" /Fe"%out%\ref671%suffix%.exe" d3d11.lib || exit /b 4
"%out%\ref671%suffix%.exe" > "%out%\ref671%suffix%.txt"
set "rc=%ERRORLEVEL%"
type "%out%\ref671%suffix%.txt"
popd
exit /b %rc%
