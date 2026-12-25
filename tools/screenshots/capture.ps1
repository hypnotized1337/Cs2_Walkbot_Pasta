# Builds the screenshot tool and the loader, then renders every README image into docs/images.
#
#   powershell -ExecutionPolicy Bypass -File tools/screenshots/capture.ps1
#
# Close PASTA first: the build has to replace build/bin/pasta.exe. See docs/SCREENSHOTS.md.
param(
    [string]$Output = (Join-Path $PSScriptRoot '..\..\docs\images'),
    [string]$Preset = 'debug-local',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$bin = Join-Path $root 'build\bin'

if (-not $SkipBuild) {
    $cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
    if (-not $cmake) {
        $cmake = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" |
            Select-Object -Last 1 -ExpandProperty FullName
    }
    if (-not $cmake) { throw 'CMake was not found.' }
    Push-Location $root
    try {
        & $cmake --preset $Preset
        if ($LASTEXITCODE) { throw 'Configure failed.' }
        & $cmake --build --preset $Preset --target pasta_screenshots pasta_loader -- -m
        if ($LASTEXITCODE) { throw 'Build failed. If the error is LNK1168, close PASTA and run this again.' }
    } finally { Pop-Location }
}

New-Item -ItemType Directory -Force $Output | Out-Null
$Output = (Resolve-Path $Output).Path
$tool = Join-Path $bin 'pasta_screenshots.exe'
& $tool $Output
$failed = $LASTEXITCODE -ne 0

# The loader draws itself with sample data and exits: no update check, no download, no game start. Its single-instance
# lock means one capture at a time. A capture needs no administrator rights, so the prompt is skipped.
$screens = [ordered]@{
    'loader-start'       = 'idle-new'
    'loader-download'    = 'downloading'
    'loader-steps'       = 'running-modules'
    'loader-done'        = 'success'
}
$work = New-Item -ItemType Directory -Force (Join-Path ([IO.Path]::GetTempPath()) 'pasta-screenshots')
$previous = $env:__COMPAT_LAYER
$env:__COMPAT_LAYER = 'RunAsInvoker'
try {
    foreach ($name in $screens.Keys) {
        $bitmap = Join-Path $work.FullName "$name.bmp"
        $started = Get-Date
        $arguments = "-shot `"$bitmap`" -t 0.9 -preview $($screens[$name]) -scale 2"
        $process = Start-Process (Join-Path $bin 'pasta_loader.exe') $arguments -PassThru
        if (-not $process.WaitForExit(20000)) { $process.Kill() }
        # An older capture may still be there; only one written by this run counts.
        if ((Test-Path $bitmap) -and (Get-Item $bitmap).LastWriteTime -ge $started) {
            & $tool --bmp $bitmap (Join-Path $Output "$name.png")
            if ($LASTEXITCODE) { $failed = $true }
        } else {
            Write-Output "FAILED  $name.png: the loader wrote no capture (is it already running?)"
            $failed = $true
        }
    }
} finally { $env:__COMPAT_LAYER = $previous }

# Every image the README shows must exist, and every image in the folder should be used.
$linked = [regex]::Matches((Get-Content -Raw (Join-Path $root 'README.md')), 'docs/images/([\w-]+\.png)') |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique
foreach ($name in $linked) {
    if (-not (Test-Path (Join-Path $Output $name))) { Write-Output "MISSING $name (linked in README.md)"; $failed = $true }
}
Get-ChildItem $Output -Filter *.png | Where-Object { $linked -notcontains $_.Name } |
    ForEach-Object { Write-Output "unused  $($_.Name)" }
if ($failed) { exit 1 }
