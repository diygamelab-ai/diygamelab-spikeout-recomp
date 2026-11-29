# Frame skip in the window (tools/frame_skip.hpp, docs/slow-players.md step 6): the window hosts a room of four alone
# (SPIKEOUT_TEST_HOST: no keystrokes) and is judged from its log. Each case passes when its own lines are there.
#
#   tools/frame-skip-window-test.ps1 [-Only fs1,fs2,fs3]
#
#   fs1  an internet room on a fast PC, every frame drawn at ~4-8 ms: frame skip never on, the room's start included
#        (its first frames, the game's network test: ~20 ms a frame there, not this PC slow to draw; the owner's)
#   fs2  a LAN room on a PC slow to draw (SPIKEOUT_TEST_DRAW_MS=14): frame skip on and kept on, the game at full speed
#        (the median of its seconds' frames run 55 or more)
#   fs3  as fs2, then the room left (SPIKEOUT_TEST_LEAVE_AT): frame skip off in single play ("out of network play")
#   fs4  an internet room with smooth motion on: a picture every refresh of the display (the median second's at least
#        95% of its rate; an internet host's pass slept a timer tick each picture: ~64 a second on a 100 Hz screen)
# The windows open on the screen and run at the arcade's speed: leave them alone. Outputs in build/frame-skip-window.
param([string[]]$Only)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Set-Location $root
$out = (New-Item -ItemType Directory -Force 'build/frame-skip-window').FullName
$roms = if (Test-Path 'build/roms/spikeofe') { (Resolve-Path 'build/roms/spikeofe').Path } else { 'Z:\Emu\spikeout-recomp\build\roms\spikeofe' }
$window = (Resolve-Path 'build/spikeout.exe').Path
$cases = [ordered]@{
    'fs1' = @{ env = @{ SPIKEOUT_TEST_HOST = '4' }; frames = 2400 }
    'fs2' = @{ env = @{ SPIKEOUT_TEST_HOST = '4'; SPIKEOUT_TEST_HOST_LAN = '1'; SPIKEOUT_TEST_DRAW_MS = '14' }; frames = 2400 }
    'fs3' = @{ env = @{ SPIKEOUT_TEST_HOST = '4'; SPIKEOUT_TEST_HOST_LAN = '1'; SPIKEOUT_TEST_DRAW_MS = '14'; SPIKEOUT_TEST_LEAVE_AT = '900' }; frames = 2400 }
    'fs4' = @{ env = @{ SPIKEOUT_TEST_HOST = '2'; SPIKEOUT_SMOOTH_LOG = '1' }; frames = 1800; smooth = $true }
}
$failed = @()
foreach ($case in $cases.Keys) {
    if ($Only -and $Only -notcontains $case) { continue }
    $c = $cases[$case]
    $d = "$out\$case"
    New-Item -ItemType Directory -Force $d | Out-Null
    Remove-Item "$d\*" -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item $window "$d\spikeout.exe" # (portable: portable.txt beside the exe, its settings and log there)
    Set-Content "$d\portable.txt" ''
    "player_name = WINDOW`nshow_fps = 1`ncheck_updates = 0`nsend_reports = 0`nsmooth_motion = $(if ($c.smooth) { 1 } else { 0 })" | Set-Content "$d\settings.ini"
    foreach ($k in $c.env.Keys) { Set-Item "Env:$k" $c.env[$k] }
    $env:SPIKEOUT_NET_DEBUG = '1'
    $p = Start-Process "$d\spikeout.exe" -ArgumentList @($roms, '--frames', "$($c.frames)") -WorkingDirectory $d `
        -RedirectStandardOutput "$d\out.txt" -RedirectStandardError "$d\err.txt" -PassThru
    foreach ($k in $c.env.Keys) { Remove-Item "Env:$k" }
    Remove-Item Env:SPIKEOUT_NET_DEBUG
    if (-not $p.WaitForExit(300000)) { $p.Kill(); $failed += "$case (didn't end)"; continue }
    $log = Get-Content "$d\out.txt"
    $why = @()
    if (-not ($log -match 'network game, seat 1 of \d')) { $why += 'no room' }
    $ons = @($log | Select-String 'frame skip on at frame (\d+)' | % { [int]$_.Matches[0].Groups[1].Value })
    $offs = @($log | Select-String 'frame skip off at frame (\d+)' | % { [int]$_.Matches[0].Groups[1].Value })
    # (the network game's own frames: the room's; single play's before it are left out)
    $room = $false
    $rates = @()
    foreach ($line in $log) {
        if ($line -match 'network game, seat') { $room = $true; $rates = @(); continue }
        if ($line -match 'SPIKEOUT_TEST_LEAVE_AT') { $room = $false }
        if ($room -and $line -match '^spikeout: ([\d.]+) frames run, ([\d.]+) shown') { $rates += [double]$Matches[1] }
    }
    $sorted = @($rates | Select-Object -Skip 12 | Sort-Object) # (after the room's start and the game's network test)
    $median = if ($sorted.Count) { $sorted[[int]($sorted.Count / 2)] } else { 0 }
    switch ($case) {
        'fs1' {
            if ($ons.Count) { $why += "on (frames $($ons -join ', '))" }
            if ($median -lt 55) { $why += "the game at $median frames a second (median), under 55" }
        }
        { $_ -in 'fs2', 'fs3' } {
            if (-not $ons.Count) { $why += 'never on' }
            elseif ($case -eq 'fs2' -and $offs.Count) { $why += "off at $($offs -join ', ') (drawing is this PC's slow part: it helps)" }
            if ($median -lt 55) { $why += "the game at $median frames a second (median), under 55" }
        }
        'fs4' {
            $pics = @(); $hz = 0
            $inroom = $false
            foreach ($line in $log) {
                if ($line -match 'network game, seat') { $inroom = $true; continue }
                if ($inroom -and $line -match '^smooth motion: (\d+) pictures .* the display ([\d.]+) Hz') { $pics += [int]$Matches[1]; $hz = [double]$Matches[2] }
            }
            $p = @($pics | Select-Object -Skip 3 | Sort-Object)
            $pm = if ($p.Count) { $p[[int]($p.Count / 2)] } else { 0 }
            $summary2 = "pictures a second: median $pm, the display $hz Hz"
            if (-not $p.Count) { $why += 'no smooth motion lines' }
            elseif ($pm -lt 0.95 * $hz) { $why += "pictures $pm a second, under 95% of the display's $hz" }
            Write-Host "  fs4: $summary2"
        }
        'fs3' {
            if (-not ($log -match 'frame skip off at frame \d+: out of network play')) { $why += 'not off after leaving' }
            if (-not ($log -match 'SPIKEOUT_TEST_LEAVE_AT: leaving')) { $why += 'the room not left' }
        }
    }
    $summary = "on: $($ons -join ', ')  off: $($offs -join ', ')  median $median frames a second in the room"
    if ($why.Count) { $failed += $case; Write-Host "$case FAILED: $($why -join '; ')  ($summary)" -ForegroundColor Red }
    else { Write-Host "$case passed  ($summary)" -ForegroundColor Green }
}
if ($failed.Count) { Write-Host "failed: $($failed -join ', ')" -ForegroundColor Red; exit 1 }
Write-Host 'all passed' -ForegroundColor Green
