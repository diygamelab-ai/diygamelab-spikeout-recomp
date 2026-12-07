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
#   fs5  the window JOINING a room of four (gamerun hosting with rollback, the window with none, every board, render
#        scale 4, smooth motion): frame skip never on (the owner's two windows, 2026-11-29: its boards' waits at the
#        meetings, for the host's inputs, were taken for this PC's work; on after the join, and for good)
#   fs6  slow to draw until frame 1500, then a little faster (SPIKEOUT_TEST_DRAW_MS=14@1500:6; 14@1500:12 was still over a
#        frame here, on again rightly): on, then off by the end (by a trial, every frame drawn again, or calm), the game
#        at full speed. The trial's own case (a PC kept in the band between kOff and kOn) is the unit test's, exactly
#   (a trial's "off ... for a trial" lines are not counted as off: fs2's each go back on)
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
    'fs5' = @{ env = @{ SPIKEOUT_MENU_KEYS = 'esc,down,enter' + (',F13' * 8) + ',enter,enter,enter'; SPIKEOUT_TEST_BOT = '402' }; frames = 3000; join = $true; smooth = $true; scale = 4 }
    'fs6' = @{ env = @{ SPIKEOUT_TEST_HOST = '4'; SPIKEOUT_TEST_HOST_LAN = '1'; SPIKEOUT_TEST_DRAW_MS = '14@1500:6' }; frames = 4200 }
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
    $scale = if ($c.scale) { "`nrender_scale = $($c.scale)" } else { '' }
    "player_name = WINDOW`nshow_fps = 1`ncheck_updates = 0`nsend_reports = 0`nsmooth_motion = $(if ($c.smooth) { 1 } else { 0 })$scale" | Set-Content "$d\settings.ini"
    $hostp = $null
    if ($c.join) { # (a room of four hosted by gamerun with rollback, as the owner's internet host; the window joins it)
        $hostp = Start-Process (Resolve-Path 'build/gamerun.exe').Path -ArgumentList @($roms, '--no-sound', '--no-2d', '--pace',
            '--input-delay', 'auto', '--net-rollback', '12', '--frames', "$($c.frames + 1500)", '--blocks', '999999999999',
            '--net-host', "fs-$case-$PID", '--seats', '4', '--net-start-alone', '--bot', '401') `
            -RedirectStandardOutput "$d\host.txt" -RedirectStandardError "$d\host.err" -NoNewWindow -PassThru
        Start-Sleep -Seconds 3
    }
    foreach ($k in $c.env.Keys) { Set-Item "Env:$k" $c.env[$k] }
    $env:SPIKEOUT_NET_DEBUG = '1'
    $p = Start-Process "$d\spikeout.exe" -ArgumentList @($roms, '--frames', "$($c.frames)") -WorkingDirectory $d `
        -RedirectStandardOutput "$d\out.txt" -RedirectStandardError "$d\err.txt" -PassThru
    foreach ($k in $c.env.Keys) { Remove-Item "Env:$k" }
    Remove-Item Env:SPIKEOUT_NET_DEBUG
    $ended = $p.WaitForExit(300000)
    if ($hostp) { if (-not $hostp.WaitForExit(60000)) { Stop-Process -Id $hostp.Id -Force -ErrorAction SilentlyContinue } }
    if (-not $ended) { $p.Kill(); $failed += "$case (didn't end)"; continue }
    $log = Get-Content "$d\out.txt"
    $why = @()
    if (-not ($log -match 'network game, seat \d of \d')) { $why += 'no room' }
    $why += @(& "$PSScriptRoot/faults-check.ps1" -Files (Get-ChildItem "$d\*.txt" | ForEach-Object FullName)) # (every machine: tools/faults.hpp)
    $ons = @($log | Select-String 'frame skip on at frame (\d+)' | % { [int]$_.Matches[0].Groups[1].Value })
    $offs = @($log | Select-String 'frame skip off at frame (\d+)(?!\d| for a trial)' | % { [int]$_.Matches[0].Groups[1].Value })
    $trials = @($log | Select-String 'frame skip off at frame (\d+) for a trial' | % { [int]$_.Matches[0].Groups[1].Value })
    $kept = @($log | Select-String 'frame skip stays off at frame (\d+)' | % { [int]$_.Matches[0].Groups[1].Value })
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
            if ($case -eq 'fs2' -and $kept.Count) { $why += "kept off after a trial at $($kept -join ', ') (still slow to draw)" }
            if ($case -eq 'fs2' -and $trials.Count -and $ons.Count -le $trials.Count) { $why += "not on again after its trial" }
            if ($median -lt 55) { $why += "the game at $median frames a second (median), under 55" }
        }
        'fs5' {
            if (-not ($log -match 'network game, seat 2 of 4')) { $why += 'never joined' }
            if ($ons.Count) { $why += "on (frames $($ons -join ', '))" }
            if ($median -lt 55) { $why += "the game at $median frames a second (median), under 55" }
        }
        'fs6' {
            if (-not $ons.Count) { $why += 'never on' }
            $lastOn = if ($ons.Count) { $ons[-1] } else { 0 }
            $lastOff = @($offs + $kept | Sort-Object)
            if (-not $lastOff.Count -or $lastOff[-1] -lt $lastOn) { $why += 'still on at the end (a little faster from frame 1500)' }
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
    $summary = "on: $($ons -join ', ')  off: $($offs -join ', ')  trials: $($trials -join ', ')  kept off: $($kept -join ', ')  median $median frames a second in the room"
    if ($why.Count) { $failed += $case; Write-Host "$case FAILED: $($why -join '; ')  ($summary)" -ForegroundColor Red }
    else { Write-Host "$case passed  ($summary)" -ForegroundColor Green }
}
if ($failed.Count) { Write-Host "failed: $($failed -join ', ')" -ForegroundColor Red; exit 1 }
Write-Host 'all passed' -ForegroundColor Green
exit 0 # (not the last window's exit code: a caller reading $LASTEXITCODE saw 1 after "all passed", 2026-12-07)
