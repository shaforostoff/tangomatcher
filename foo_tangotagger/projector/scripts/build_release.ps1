<#
.SYNOPSIS
    Builds the Tango Projector app, runs the tests, and puts TangoProjector.exe
    in dist\. 32 bit, which runs everywhere. The foobar2000 component is built
    by ..\scripts\build_release.ps1.
#>
$ErrorActionPreference = 'Stop'
$root  = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build\x86'

function Invoke-Checked([string] $what, [scriptblock] $action) {
    & $action
    if ($LASTEXITCODE -ne 0) { throw "$what failed with exit code $LASTEXITCODE" }
}
Invoke-Checked 'configure' { cmake -S $root -B $build -A Win32 }
Invoke-Checked 'build'     { cmake --build $build --config Release --parallel }
Invoke-Checked 'tests'     { ctest --test-dir $build -C Release --output-on-failure }
New-Item -ItemType Directory -Force "$root\dist" | Out-Null
Copy-Item "$build\win_tangoprojector\Release\TangoProjector.exe" "$root\dist" -Force
Get-Item "$root\dist\TangoProjector.exe" | Format-Table Name, Length
