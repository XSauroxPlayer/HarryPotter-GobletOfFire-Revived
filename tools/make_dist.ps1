# Builds the playable release: the game folder from the European DVD, plus our d3d9.dll, launcher, settings and
# readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 [-Iso "path\to\the DVD image"]
#        [-Src "path\to\0compressed.zip unpacked"] [-Exe "path\to\the unprotected gof_f.exe"]
# Writes dist\Harry Potter e il Calice di Fuoco\ and dist\HarryPotter-GobletOfFire-Revived.zip. Needs Python 3, 7-Zip
# and Visual Studio 2022 (C++).
param([string]$Iso = "", [string]$Src = "", [string]$Exe = "")
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "Harry Potter e il Calice di Fuoco"
$zip = Join-Path $dist "HarryPotter-GobletOfFire-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
$srcArgs = @()
if ($Iso) { $srcArgs += "--iso", $Iso }
if ($Src) { $srcArgs += "--src", $Src }
if ($Exe) { $srcArgs += "--exe", $Exe }
python (Join-Path $root "tools\build.py") @srcArgs --out $game --port
if ($LASTEXITCODE) { throw "tools\build.py failed" }
# everything the game needs, the C runtime of 2003 too
foreach ($f in "HarryPotterGobletOfFire.exe", "GoFRevived.ini", "README-Revived.txt", "gof_f.exe", "d3d9.dll",
               "MSVCR71.DLL", "data.big", "movies.big", "music.big", "speech.big") {
    if (-not (Test-Path (Join-Path $game $f))) { throw "$f missing from $game" }
}
# Nothing of anyone's play: the folder is made from the original files only, but check (saves, log, the port's
# registry file).
$personal = Get-ChildItem $game -Recurse -File | Where-Object { $_.Extension -eq '.log' -or $_.Name -eq 'registry.ini' }
if ($personal) { throw "not for the release: $($personal.FullName -join ', ')" }
if (Test-Path (Join-Path $game "Save")) { throw "not for the release: Save" }

& $sevenZip a -tzip -mx=7 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
$size = (Get-Item $zip).Length
if ($size -ge 2GB) { throw "$zip is $([math]::Round($size / 1GB, 2)) GB: GitHub's release assets stop at 2 GB" }
Write-Output "$zip ($([math]::Round($size / 1MB, 1)) MB)"
