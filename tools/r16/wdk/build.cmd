@echo off
setlocal
if not defined WDK_ROOT set "WDK_ROOT=%TEMP%\vigil-r16-wdk\c"
if not defined OUT set "OUT=%TEMP%\vigil-r16-wdk\out"
set "V=10.0.26100.0"
if not defined KMDF_MINOR set "KMDF_MINOR=33"
if not defined VCToolsInstallDir set "VCToolsInstallDir=%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.52.37025"
set "SDK=%ProgramFiles(x86)%\Windows Kits\10"
set "PATH=%VCToolsInstallDir%\bin\Hostx64\x64;%PATH%"
set "INCLUDE=%VCToolsInstallDir%\include;%WDK_ROOT%\Include\%V%\shared;%SDK%\Include\%V%\shared;%SDK%\Include\%V%\ucrt;%SDK%\Include\%V%\um"
set "LIB=%VCToolsInstallDir%\lib\x64;%SDK%\Lib\%V%\ucrt\x64;%SDK%\Lib\%V%\um\x64"
if not exist "%OUT%" mkdir "%OUT%"
pushd "%OUT%" || exit /b 3
set "KM=%WDK_ROOT%\Include\%V%\km"
cl /nologo /c /kernel /O2 /W4 /GS /Zl /D_AMD64_ /DAMD64 /D_WIN32_WINNT=0x0A00 /DNTDDI_VERSION=0x0A00000C /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=%KMDF_MINOR% /DKMDF_MINIMUM_VERSION_REQUIRED=%KMDF_MINOR% /I"%KM%" /I"%KM%\crt" /I"%WDK_ROOT%\Include\wdf\kmdf\1.%KMDF_MINOR%" "%~dp0driver.c" || goto fail
link /nologo /nodefaultlib /driver /subsystem:native /entry:FxDriverEntry /machine:x64 /out:vgwdk.sys driver.obj /libpath:"%WDK_ROOT%\Lib\%V%\km\x64" /libpath:"%WDK_ROOT%\Lib\wdf\kmdf\x64\1.%KMDF_MINOR%" wdfdriverentry.lib wdfldr.lib ntoskrnl.lib BufferOverflowK.lib || goto fail
cl /nologo /O2 /W4 "%~dp0client.c" /Fe:vgwdk.exe /link advapi32.lib || goto fail
dumpbin /imports vgwdk.sys > imports.txt || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
