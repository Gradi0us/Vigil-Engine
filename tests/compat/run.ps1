# Chạy mọi bộ dò trên Windows thật, ghi đáp án: <Out>/<arch>/<bộ dò>.<mục>.txt. Chạy hai lượt để biết dòng nào không ổn định.
#   pwsh tests/compat/run.ps1 -Probes out/probes -Out out/win11/a
param([string]$Probes = 'out/probes', [string]$Out = 'out/win11/a', [int]$Seconds = 90)
$ErrorActionPreference = 'Continue'
$enc = New-Object System.Text.UTF8Encoding $false
function Run([string]$exe, [string]$cwd, [string]$argline) {
    $p = New-Object System.Diagnostics.Process
    $p.StartInfo.FileName = $exe
    $p.StartInfo.Arguments = $argline
    $p.StartInfo.WorkingDirectory = $cwd
    $p.StartInfo.UseShellExecute = $false
    $p.StartInfo.RedirectStandardOutput = $true
    $p.StartInfo.RedirectStandardError = $true
    $p.StartInfo.RedirectStandardInput = $true
    $p.StartInfo.StandardOutputEncoding = [System.Text.Encoding]::GetEncoding(28591) # giữ nguyên từng byte
    [void]$p.Start()
    $p.StandardInput.Close()
    $so = $p.StandardOutput.ReadToEndAsync()
    $se = $p.StandardError.ReadToEndAsync()
    if (-not $p.WaitForExit($Seconds * 1000)) { try { $p.Kill($true) } catch {}; $code = 'timeout' } else { $code = '{0:x8}' -f $p.ExitCode }
    $text = ''
    if ($so.Wait(5000)) { $text = $so.Result }
    return @($text, $code)
}
foreach ($arch in 'x64', 'x86') {
    $src = Join-Path $Probes $arch
    if (-not (Test-Path $src)) { continue }
    $dst = (New-Item -ItemType Directory -Force (Join-Path $Out $arch)).FullName
    Get-ChildItem $src -Filter *.exe | Sort-Object Name | ForEach-Object {
        $name = $_.BaseName
        $work = (New-Item -ItemType Directory -Force (Join-Path $env:RUNNER_TEMP "run/$arch/$name")).FullName
        Copy-Item "$src/*.dll" $work -ErrorAction SilentlyContinue
        Copy-Item $_.FullName $work
        $exe = Join-Path $work $_.Name
        $listFile = Join-Path $src "$name.sections"
        if (Test-Path $listFile) { $sections = Get-Content $listFile }
        else { $r = Run $exe $work '--list'; $sections = $r[0] -split "`r?`n" | Where-Object { $_ -match '^[A-Za-z0-9_\-]+$' } }
        $sections | Set-Content "$dst/$name.list"
        foreach ($s in $sections) {
            $r = Run $exe $work $s
            [System.IO.File]::WriteAllBytes("$dst/$name.$s.txt", [System.Text.Encoding]::GetEncoding(28591).GetBytes($r[0] + "#exit $($r[1])`n"))
            if ($r[1] -eq 'timeout') { Write-Host "hết giờ: $arch $name $s" }
        }
    }
    Write-Host "$arch : $((Get-ChildItem $dst -Filter *.txt).Count) mục"
}
