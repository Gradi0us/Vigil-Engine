# Dịch mọi bộ dò bằng MSVC (chạy trên máy Windows có Visual Studio). Mỗi kiến trúc chạy trong một tiến trình pwsh riêng:
#   pwsh tests/compat/build.ps1 -Arch x64 -Out out/probes
param([Parameter(Mandatory)][string]$Arch, [string]$Out = 'out/probes')
$ErrorActionPreference = 'Continue'
$here = $PSScriptRoot
$repo = (Resolve-Path "$here/../..").Path
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
cmd /c "`"$vs\VC\Auxiliary\Build\vcvarsall.bat`" $Arch > nul && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] } }
$dir = New-Item -ItemType Directory -Force (Join-Path $Out $Arch)
$obj = New-Item -ItemType Directory -Force (Join-Path $env:RUNNER_TEMP "obj-$Arch")
$fail = @()
$libdir = New-Item -ItemType Directory -Force (Join-Path $obj 'lib') # thư viện nhập của DLL đi kèm, tách khỏi .lib do EXE tự sinh

function Build([string]$src, [string]$name, [string[]]$extra, [string[]]$link) {
    $o = New-Item -ItemType Directory -Force (Join-Path $obj $name)
    $args = @('/nologo', '/W3', '/O2', '/utf-8', "/I$here", "/Fo$o\", "/Fd$o\") + $extra + @($src, "/Fe$dir\$name") + @('/link', '/INCREMENTAL:NO') + $link
    $log = & cl @args 2>&1
    if ($LASTEXITCODE -ne 0) { $script:fail += "$Arch $name"; Write-Host "::group::LỖI $Arch $name"; $log | Select-String -Pattern 'error' | Select-Object -First 15 | ForEach-Object { Write-Host $_ }; Write-Host '::endgroup::' }
}
function LinkArgs([string]$src) {
    $l = Select-String -Path $src -Pattern '^//\s*LINK:\s*(.*)$' | ForEach-Object { $_.Matches[0].Groups[1].Value -split '\s+' } | Where-Object { $_ }
    return @($l)
}

$probes = Join-Path $here 'probes'
Get-ChildItem $probes -Filter *.dll.c | ForEach-Object {
    $base = $_.Name -replace '\.dll\.c$', ''
    Build $_.FullName "$base.dll" @('/MT', '/LD') (@("/IMPLIB:$libdir\$base.lib") + (LinkArgs $_.FullName))
}
Get-ChildItem $probes -File | Where-Object { ($_.Extension -eq '.c' -or $_.Extension -eq '.cpp') -and $_.Name -notlike '*.dll.c' } | ForEach-Object {
    $base = $_.BaseName
    $cpp = @(); if ($_.Extension -eq '.cpp') { $cpp = @('/std:c++20', '/EHsc') }
    $link = LinkArgs $_.FullName
    $link += "/LIBPATH:$libdir"; $link += "/IMPLIB:$obj\$base-exe.lib"
    if (Test-Path "$libdir\$base.lib") { $link += "$libdir\$base.lib" }
    Build $_.FullName "$base.exe" (@('/MT') + $cpp) $link
    # Bản nối CRT động (/MD): cách duy nhất đo CRT và xử lý ngoại lệ C++ của chính engine
    if ($_.Name -in 'cpu__crt_format.c', 'cpu__crt_misc.c', 'cpu__cxx_eh.cpp', 'cpu__cxx_std.cpp') {
        Build $_.FullName "${base}__md.exe" (@('/MD') + $cpp) $link
    }
}
# Bộ đối chiếu có sẵn của engine (tools/so_that.py)
Build "$repo\engine\guest\that.c" 'that__that.exe' @('/MT', "/I$repo\engine\guest") @('ws2_32.lib', 'user32.lib', 'gdi32.lib', 'advapi32.lib', 'ole32.lib', 'shell32.lib', 'version.lib', 'synchronization.lib', 'ntdll.lib')
'handles sync threads memory files modules registry text window gdi net native'.Split(' ') | Set-Content "$dir\that__that.sections"

# Chương trình .NET (Framework 4 có sẵn trong Windows)
$csc = if ($Arch -eq 'x64') { "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe" } else { "$env:WINDIR\Microsoft.NET\Framework\v4.0.30319\csc.exe" }
Get-ChildItem $probes -Filter *.cs | ForEach-Object {
    $log = & $csc /nologo /optimize+ /platform:$Arch /out:"$dir\$($_.BaseName).exe" $_.FullName 2>&1
    if ($LASTEXITCODE -ne 0) { $fail += "$Arch $($_.BaseName)"; $log | ForEach-Object { Write-Host $_ } }
}
$n = (Get-ChildItem $dir -Filter *.exe).Count
Write-Host "$Arch : $n chương trình, $($fail.Count) lỗi dịch"
$fail | Set-Content "$dir\build-errors.txt"
exit 0
