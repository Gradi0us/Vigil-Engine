# R16.2 · Independent WDK fixture

This sample uses Microsoft KMDF headers and the Microsoft FxDriverEntry stub, without manual WDF table declarations. It creates a software control device, returns one constant ULONG through a read-only buffered request, rejects a short buffer and unloads. No hardware, third-party drivers or game files are involved.

## Rebuild

Use MSVC x64, the Windows SDK 10.0.26100.0 and [Microsoft.Windows.WDK.x64 10.0.26100.6584](https://www.nuget.org/packages/Microsoft.Windows.WDK.x64/10.0.26100.6584). The build uses existing headers and libraries and does not install the WDK or a driver. From this directory in PowerShell, after obtaining the NuGet package:

~~~powershell
$kit = Join-Path $env:TEMP 'vigil-r16-wdk'
$file = Join-Path $kit 'wdk.nupkg'
if ((Get-FileHash $file -Algorithm SHA256).Hash -ne 'C393D03DFB640B5C92F546B32F6770EF68CD3AAF691956E7D66D8E2C28A1B55E') { throw 'Unexpected WDK package' }
python -m zipfile -e $file $kit
if ($LASTEXITCODE) { throw 'Extract WDK' }
$env:WDK_ROOT = Join-Path $kit 'c'
foreach ($minor in 15,33) {
    $env:KMDF_MINOR = "$minor"
    $env:OUT = Join-Path $kit "build-$minor"
    .\build.cmd
    if ($LASTEXITCODE) { throw "Build 1.$minor failed" }
    Get-Content "$env:OUT\imports.txt"
    Get-FileHash "$env:OUT\vgwdk.sys","$env:OUT\vgwdk.exe"
}
~~~

Set VCToolsInstallDir for a different MSVC installation. Both KMDF 1.15 and 1.33 builds import WdfLdrQueryInterface, WdfVersionBind, WdfVersionUnbind, WdfVersionBindClass and WdfVersionUnbindClass from WDFLDR.SYS. Their NT imports are DbgPrintEx, KeBugCheckEx and RtlCopyUnicodeString. Importing a function does not prove that the program calls it or that the implementation is complete.

## Test boundary

Use a fresh private Vigil guest root for each build with he.driver=1. Provide vgwdk.sys and vgwdk.exe together in the guest. Only the Vigil lab harness should pass --vigil-lab to the client. Without it, the client exits with status 64 before accessing the service manager. Never run this service-creating test on host Windows. The driver is unsigned. Do not install it or change host security settings.

Check each named result, exit status zero and the final WDK PASS marker. A successful compile or loading the PE alone does not verify the I/O contract. Keep sample hashes, engine hash, selected KMDF version and captured stdout/stderr for each run. The fixture covers the WDK integration path, not arbitrary drivers, class extensions, physical device access or Windows kernel parity.

## R19 lifecycle regression

Run the one-cycle smoke test first for each KMDF version. After it passes, use another fresh private Vigil guest root and pass both guest arguments `--vigil-lab --stress` through the same lab harness. Never invoke the EXE on Windows. The client repeats creation, start, I/O, stop, unload and deletion in the same guest process. This exercises reuse of the same service name and device link. It checks 100 marker reads, one short-buffer failure and 10 asynchronous cancellation completions per cycle. Every cancellation must deliver one aborted completion and no second packet within 100 ms. Allow 600 seconds for each build, including at least 100 seconds of deliberate duplicate-packet checks.

Require exit status zero, a final `cycle=100 reads=10000 cancels=1000 failed=0` line and `WDK PASS`. A failed check stops further cycles after cleanup. Exit 67 indicates an outstanding request without its expected completion packet. Treat a timeout, missing markers or a nonzero exit as failure and discard that guest root. The stress test is sequential and does not establish concurrent queue correctness.
