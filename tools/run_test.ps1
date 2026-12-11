# Background test run of game\gof_f.exe: a framed window behind the others that is never activated, no sound, the
# real keyboard, mouse and pads unused (wrapper/src/test.c), so the PC stays usable. The player's registry.ini (the
# game's settings) and saved games (Save) are set aside and come back afterwards: each run starts from the default
# settings and no saved game, unless -KeepSaves (then both stay as the run leaves them, in a copy made for tests:
# scratch\test_state). The port saves the picture it shows every -Frames seconds in scratch\frames; a contact sheet
# goes to scratch\sheet.png. Prints the end of the run, any crash, the port's log, and checks that nothing was written
# to the registry or to AppData.
# Usage: pwsh -File tools/run_test.ps1 [-Seconds 40] [-Frames 3] [-Events "10:key:enter 15:pad:a"] [-Level 2]
#        [-Set "display.max_fps=30"] [-Grep regex] [-Fullscreen] [-KeepSaves] [-GameDir dist\x]
# -Fullscreen: [display] mode as in GoFRevived.ini (borderless over the monitor), behind the others, never activated.
# -Events: see wrapper/src/test.c (key, down, up, type, pad, lstick, rstick, mouse, click, wheel, focus).
# -Set: "section.key=value ..." written to GoFRevived.ini for this run only (restored afterwards).
param([int]$Seconds = 40, [double]$Frames = 3, [string]$Events = "", [int]$Level = 2, [string]$Set = "",
      [string]$Grep = "", [string]$GameDir = "", [switch]$KeepSaves, [switch]$Fullscreen, [int]$LogLines = 200)
$root = Split-Path -Parent $PSScriptRoot
$game = if ($GameDir) { (Resolve-Path $GameDir).Path } else { Join-Path $root "game" }
$exe = Join-Path $game "gof_f.exe"
$ini = Join-Path $game "GoFRevived.ini"
$log = Join-Path $game "GoFRevived.log"
$frameDir = Join-Path $root "scratch\frames"
if (Get-Process gof_f -ErrorAction SilentlyContinue) { "gof_f.exe is already running (the user may be playing): not starting"; exit 1 }

$saved = if (Test-Path $ini) { Get-Content $ini -Raw } else { $null }
if ($Set) {
    Add-Type -Namespace W -Name P -MemberDefinition '[DllImport("kernel32.dll")] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);'
    foreach ($kv in ($Set -split " " | Where-Object { $_ })) {
        $k, $v = $kv -split "=", 2
        $sec, $key = $k -split "\.", 2
        [W.P]::WritePrivateProfileString($sec, $key, $v, $ini) | Out-Null
    }
}
# the player's state aside; tests keep theirs in scratch\test_state
$state = Join-Path $root "scratch\test_state"
$aside = Join-Path $root "scratch\player_aside"
if (Test-Path $aside) { throw "$aside exists: an earlier run did not put the player's settings and saves back" }
New-Item -ItemType Directory -Force $aside, $state | Out-Null
foreach ($n in "registry.ini", "Save") {
    $p = Join-Path $game $n
    if (Test-Path $p) { Move-Item $p $aside }
    $t = Join-Path $state $n
    if ($KeepSaves -and (Test-Path $t)) { Copy-Item $t $game -Recurse }
}

$diKey = "HKCU\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\DirectInput"
$regBefore = (reg.exe query $diKey /s 2>$null | Select-String -SimpleMatch "GOF_F.EXE").Count
$appData = Join-Path $env:LOCALAPPDATA "Electronic Arts\Harry Potter and the Goblet of Fire"
$appDataBefore = Test-Path $appData

$env:GOF_TEST_BACKGROUND = "1"
$env:GOF_TEST_FULLSCREEN = if ($Fullscreen) { "1" } else { "0" }
$env:GOF_TEST_MUTE = "1"
$env:GOF_INPUT = $Events
$env:GOF_LOG_LEVEL = $Level
$env:GOF_FRAMES = $Frames
$env:GOF_FRAMES_DIR = $frameDir
$env:GOF_WATCHDOG = "1"
Remove-Item $frameDir -Recurse -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $frameDir | Out-Null
Remove-Item $log -ErrorAction SilentlyContinue
$t0 = Get-Date
$p = Start-Process -FilePath $exe -WorkingDirectory $game -PassThru
if (-not $p.WaitForExit($Seconds * 1000)) {
    $p.Refresh(); "game still running after $Seconds s ({0:n1} s of CPU): closing it" -f $p.TotalProcessorTime.TotalSeconds
    Stop-Process -Id $p.Id -Force
} else { "game exited after {0:n1} s with code 0x{1:X8}" -f ((Get-Date) - $t0).TotalSeconds, $p.ExitCode }
Start-Sleep -Seconds 1
if ($null -ne $saved) { Set-Content -Path $ini -Value $saved -NoNewline }
foreach ($n in "registry.ini", "Save") {
    $p2 = Join-Path $game $n
    if ($KeepSaves) { Remove-Item (Join-Path $state $n) -Recurse -Force -ErrorAction SilentlyContinue; if (Test-Path $p2) { Move-Item $p2 $state } }
    else { Remove-Item $p2 -Recurse -Force -ErrorAction SilentlyContinue }
    $a = Join-Path $aside $n
    if (Test-Path $a) { Move-Item $a $game }
}
Remove-Item $aside -Recurse -Force

Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $t0 } -ErrorAction SilentlyContinue |
    Where-Object { $_.Message -match 'gof_f.exe' } | ForEach-Object { "CRASH: " + (($_.Message -split "`n")[0..6] -join " | ") }
python (Join-Path $PSScriptRoot "sheet.py") $frameDir (Join-Path $root "scratch\sheet.png")

"---- registry and AppData"
$written = $false
foreach ($k in @("HKCU\Software\EA Games\Harry Potter and the Goblet of Fire",
                 "HKCU\Software\Electronic Arts\EAUK\Harry Potter and the Goblet of Fire",
                 "HKLM\SOFTWARE\Electronic Arts\Harry Potter and the Goblet of Fire",
                 "HKLM\SOFTWARE\WOW6432Node\Electronic Arts\Harry Potter and the Goblet of Fire")) {
    if (reg.exe query $k 2>$null) { "PRESENT: $k"; $written = $true }
}
$regAfter = (reg.exe query $diKey /s 2>$null | Select-String -SimpleMatch "GOF_F.EXE").Count
if ($regAfter -gt $regBefore) { "WRITTEN: DirectInput's MediaProperties entry for GOF_F.EXE"; $written = $true }
if (-not $appDataBefore -and (Test-Path $appData)) { "WRITTEN: $appData"; $written = $true }
if (-not $written) { "nothing written" }

if (Test-Path $log) {
    "---- GoFRevived.log"
    $lines = Get-Content $log
    if ($Grep) { $lines = $lines | Select-String $Grep }
    $lines | Select-Object -First $LogLines
}
