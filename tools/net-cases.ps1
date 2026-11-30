# Network play's combined cases (docs/test-matrix.md: every gap the owner asked to have tested, 2026-11-26/27):
# gamerun players on this PC from power-on (no saved state needed), each a bot (--bot: pressing all the time, coins
# every 3,000 frames), at the arcade's pace with rollback 12 and the room timing plan (--input-delay auto), joining,
# leaving, vanishing, watching and slowed on a schedule. A case passes when every machine still there at the end:
#   - ended with "0 hash checks differed" (all the same game);
#   - waited at most 1 s for inputs (the room not held), unless the case is about a wait;
#   - got to its last frame (nothing stood still: still running 90 s after its time is a failure);
#   - stepped aside only where the case wants it (a room's pause isn't a slow PC: the 2026-11-26 bug);
#   - took its seat, if it joined as a player; got the game, if it watched;
#   - saved no false "node" problem (the made-packet check) and no "no state of it came" wait.
#
#   tools/net-cases.ps1 [-Only g13o,g17,...] [-Exe buildgamerun.exe] [-Modes e,o] [-Frames 9000] [-MinFps 55] [-MaxPauseMs 500] [-BusyCpu 90]
#
# Each case runs in every board (e) and one board (o) unless its name ends in e or o already. Out-of-play moments are
# made by setting every player's TIME (game_timer1-4, 0x1062B0: frames, big-endian words) to 30 frames on every
# machine at the same frame (so every machine's game stays the same): every player on the continue screen ~30
# frames later. Outputs: build/net-cases/CASE-MACHINE.txt.
param([string[]]$Only, [string]$Exe = 'build\gamerun.exe', [string[]]$Modes = @('e', 'o'), [int]$Frames = 9000, [double]$MinFps = 55.0, [int]$BusyCpu = 90, [int]$MaxPauseMs = 500)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Set-Location $root
$out = 'build/net-cases'
New-Item -ItemType Directory -Force $out | Out-Null
$roms = if (Test-Path 'build/roms/spikeofe') { (Resolve-Path 'build/roms/spikeofe').Path } else { 'Z:\Emu\spikeout-recomp\build\roms\spikeofe' }
$exe = (Resolve-Path $Exe).Path
$fps = 57.52
function F($frame) { [int]($frame / $fps) } # (the seconds after the host's start a frame comes, at the arcade's pace)

# A machine: its name, when it starts (s after the host), its options; -Env its own environment; -Kill s: stopped then
# without a word (a closed lobby, a crash before the start); -Watch: a spectator; -Aside: may step aside (the case's
# slowed one); -Leaves: leaves on purpose (its own end not checked).
function M($name, $at, $opts = @(), [hashtable]$Env = @{}, $Kill = 0, [switch]$Watch, [switch]$Aside, [switch]$Leaves) {
    @{ name = $name; at = $at; opts = $opts; env = $Env; kill = $Kill; watch = [bool]$Watch; aside = [bool]$Aside;
       leaves = [bool]$Leaves -or ($opts -contains '--net-leave-at') -or ($opts -contains '--net-vanish-at') }
}
# Every player's time set to 30 frames at FRAME on every board (the out-of-play cases: everyone on continue soon after)
function TimeOut($frame) {
    $p = @()
    foreach ($b in 0..3) { foreach ($t in 0..3) {
        $a = 0x1062B0 + 2 * $t
        $p += @('--poke', ('{0}:{1:X}=00@{2}' -f $b, $a, $frame), '--poke', ('{0}:{1:X}=1E@{2}' -f $b, ($a + 1), $frame))
    } }
    $p
}
# One seat's player's time held at 0 for 600 frames from FRAME on every board (time up comes only while the player stands,
# player_time_up 0x5B938: a bot pressing all the time stands now and then): that player alone out of play (its game
# over ~840 frames on; its bot's next start, at a multiple of 3,000 frames, a new game), the others fighting on. (Set
# to 30 once, a 3-player game gave that player time back before it ran out, 2026-11-27)
function TimeOutSeat($seat, $frame) {
    $p = @()
    $a = 0x1062B0 + 2 * $seat
    foreach ($b in 0..3) { $p += @('--poke', ('{0}:{1:X}=00@{2}:600' -f $b, $a, $frame), '--poke', ('{0}:{1:X}=00@{2}:600' -f $b, ($a + 1), $frame)) }
    $p
}
$leave = { param($f) @('--net-leave-at', "$f") }
$vanish = { param($f) @('--net-vanish-at', "$f") }
$far = @{ SPIKEOUT_TEST_LATENCY = '75'; SPIKEOUT_TEST_LATENCY_IN = '75' } # (150 ms round trip, half each way as a real link: 2026-11-28)
$slow = { param($from, $to) @{ SPIKEOUT_TEST_PLAY_MS = "${from}:25:${to}" } }
$out6 = 6000 # (the out-of-play moment: every time out at 6,000, the continue screens from ~6,030)

$cases = [ordered]@{
    # --- today's bugs, as regression tests
    'g13' = @{ m = @((M 'host' 0 (& $leave 5000)), (M 'p2' 4), (M 'p3' 20)) }                            # the host leaves (one board: the owner's hang)
    'g20' = @{ m = @((M 'host' 0 (& $vanish 5000)), (M 'p2' 4), (M 'p3' 20)) }                           # the host vanishes: no false step aside in the drop
    'g17' = @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20 (& $leave 4000)), (M 'p4' ((F 4000) + 15))) }  # a player leaves, another joins (a rejoin)
    # --- joins combined with other events
    'g3'  = @{ m = @((M 'host' 0 (& $leave 4000)), (M 'p2' 4), (M 'p3' 20), (M 'p4' ((F 4000) + 15))) }  # a join after the host left
    'g11' = @{ m = @((M 'host' 0 (& $leave 4100)), (M 'p2' 4), (M 'p3' (F 4000))) }                      # the host leaves while a joiner catches up
    'g2'  = @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 60), (M 'p4' 60)) }                               # two joiners at once
    'g6'  = @{ m = @((M 'host' 0), (M 'p2' 4 (& $leave ((60 * $fps) + 40))), (M 'p3' 60)) }              # a leave while the joiner's state is on its way
    'g6v' = @{ m = @((M 'host' 0), (M 'p2' 4 (& $vanish ((60 * $fps) + 40))), (M 'p3' 60)) }             # the same, a vanish
    # (the joiner a second later: every board's state shared at a frame after the vanish, a helper gone by then: the host
    # and helpers stood ~3 s there until the drop, waiting for its inputs, 2026-11-30)
    'g6vl'= @{ m = @((M 'host' 0), (M 'p2' 4 (& $vanish ((60 * $fps) + 40))), (M 'p3' 61)) }
    'g7'  = @{ m = @((M 'host' 0 (& $leave 4000)), (M 'p2' 4), (M 'p3' 20 (& $leave 4100)), (M 'p4' 30)) } # a player leaves right after the host change
    'g12' = @{ m = @((M 'host' 0 (& $leave 4000)), (M 'p2' 4 (& $leave 4600)), (M 'p3' 20), (M 'p4' 30)) } # a second host change
    # --- out of play (every player on continue from ~6,030)
    'g1'  = @{ all = (TimeOut $out6); m = @((M 'host' 0), (M 'p2' 4), (M 'p3' ((F $out6) + 2))) }        # a join while everyone is on continue
    'g5'  = @{ all = (TimeOut $out6); m = @((M 'host' 0), (M 'p2' 4 (& $leave ($out6 + 120))), (M 'p3' 20)) } # a leave on continue
    'g5v' = @{ all = (TimeOut $out6); m = @((M 'host' 0), (M 'p2' 4 (& $vanish ($out6 + 120))), (M 'p3' 20)) }
    'g10' = @{ all = (TimeOut $out6); m = @((M 'host' 0 (& $leave ($out6 + 120))), (M 'p2' 4), (M 'p3' 20)) } # the host leaves on continue
    'g14' = @{ all = (TimeOut $out6); m = @((M 'host' 0), (M 'p2' 4), (M 's1' ((F $out6) + 2) -Watch)) }   # a spectator comes on continue
    'g18' = @{ all = (TimeOut $out6); m = @((M 'host' 0), (M 'p2' 4 -Env (& $slow $out6 ($out6 + 1500)) -Aside), (M 'p3' 20)) } # a slow PC on continue
    # --- spectators with other events
    'g15' = @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 60), (M 's1' 61 -Watch)) }                        # a spectator comes during a join
    'g16' = @{ m = @((M 'host' 0), (M 'p2' 4 (& $leave 5000)), (M 's1' 30 @('--net-spectate-seat', '1') -Watch)) } # the watched player leaves
    # --- coins at the same moment as a join or a host change (the bots coin at frames 3,000, 6,000 ...)
    'g21' = @{ m = @((M 'host' 0 (& $leave 2995)), (M 'p2' 4), (M 'p3' 20), (M 'p4' (F 3000))) }
    # --- a slow PC and a far player at each moment
    'g22' = @{ m = @((M 'host' 0), (M 'p2' 4 -Env (& $slow 3000 4500) -Aside), (M 'p3' 20)) }             # slowed in a fight: steps aside, comes back
    'g22j'= @{ m = @((M 'host' 0), (M 'p2' 4 -Env (& $slow 3400 4500) -Aside), (M 'p3' (F 3500))) }       # slowed while another joins
    'g23' = @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20 -Env $far), (M 'p4' 60)) }                     # a far player, a joiner comes
    'g23l'= @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20 (& $leave 5000) -Env $far)) }                  # a far player leaves
    'g23h'= @{ m = @((M 'host' 0 (& $leave 5000)), (M 'p2' 4), (M 'p3' 20 -Env $far)) }                  # the host leaves with a far player in
    'g24' = @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20 -Env $far)) }                                  # a far player, one board: no false node alarms
    # (g24 and g26-g31 were one board only until 2026-11-29; every board too since (the owner): want_one, a line wanted in
    # the one-board run alone, the spoken cabinet being one board's)
    # --- one player out of play while the others fight (step 5, option 3: its cabinet spoken for by its machine on the
    # one-board machines, its real packets put in; back to its real board at its coin or start and when the team takes it)
    'g26' = @{ all = (TimeOutSeat 0 4500); want_one = $true; want = @{ p2 = 'its packets its machine.s .*\(spoken\)'; p3 = 'its packets its machine.s .*\(spoken\)' };
               m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20)) }
    'g27' = @{ all = (TimeOutSeat 1 4500); want_one = $true; want = @{ host = 'its packets its machine.s .*\(spoken\)' };
               m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20)) }                                           # the out one a joiner's, seen by the host
    'g28' = @{ all = (TimeOutSeat 2 4500); want_one = $true; want = @{ host = 'its packets its machine.s .*\(spoken\)'; p2 = 'its packets its machine.s .*\(spoken\)'; p4 = 'its packets its machine.s .*\(spoken\)' };
               m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20), (M 'p4' 30)) }                              # four players, one out
    'g29' = @{ all = ((TimeOutSeat 1 4500) + (TimeOutSeat 3 4600)); want_one = $true; want = @{ host = 'its packets its machine.s .*\(spoken\)'; p3 = 'its packets its machine.s .*\(spoken\)' };
               m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20), (M 'p4' 30)) }                              # four players, two out
    # --- a machine's board failing (GAMERUN_TEST_FAIL): the game stops there with the reason, its machine leaves with a
    # goodbye, the others play on (2026-11-27: a board gone on an error had left the room standing still)
    'g30' = @{ want = @{ host = 'said goodbye: its cabinet let go'; p3 = 'said goodbye: its cabinet let go' };
               m = @((M 'host' 0), (M 'p2' 4 -Env @{ GAMERUN_TEST_FAIL = '1@4500' } -Leaves), (M 'p3' 20)) }
    # --- everyone out of play (attract, before the bots' first coin at 3,000): four machines on one board, nobody
    # speaking for anybody, the attract demo linking them now and then (2026-11-27's stalls were there; the many-room
    # stress of it: tools/net-attract-stress.ps1)
    'g31' = @{ m = @((M 'host' 0), (M 'p2' 3), (M 'p3' 6), (M 'p4' 9)) }
    # --- a joiner reaching its cabinet's frame ahead of the room (the others' inputs reach it 60 ms late, its own go out at
    # once): its first frames of play run on guesses (g10e/g21e's made packets at the seat's frame, 2026-11-29/30)
    'g32' = @{ m = @((M 'host' 0), (M 'p2' 4), (M 'p3' 20 -Env @{ SPIKEOUT_TEST_LATENCY_IN = '60' })) }
    # --- before the start (no --net-start-alone: the host waits for its seats)
    'g4'  = @{ wait = $true; seats = 3; m = @((M 'host' 0), (M 'p2' 3), (M 'p3' 5 -Kill 8 -Leaves), (M 'p4' 12)) }  # a joiner gone from the lobby
    'g8'  = @{ wait = $true; seats = 3; ends = $true; m = @((M 'host' 0 -Kill 8 -Leaves), (M 'p2' 3), (M 'p3' 5)) } # the host gone before the start: the room closes, nobody hangs
}
$failed = @()
foreach ($case in $cases.Keys) {
    $def = $cases[$case]
    $modes = if ($case -match '(e|o)$' -and $case -notmatch '^g\d+$') { @($Matches[1]) } else { $Modes }
    foreach ($mode in $modes) {
        $tag = if ($case -match '(e|o)$' -and $case -notmatch '^g\d+$') { $case } else { "$case$mode" }
        if ($Only -and $Only -notcontains $tag -and $Only -notcontains $case) { continue }
        Remove-Item "$out/$tag-*" -ErrorAction SilentlyContinue
        $game = "nc-$tag-$PID"
        $common = @($roms, '--no-sound', '--no-2d', '--pace', '--input-delay', 'auto', '--frames', "$Frames",
                    '--blocks', '999999999999')
        if ($mode -eq 'o') { $common += @('--net-one-board', '1') }
        if ($def.all) { $common += $def.all }
        $env:GAMERUN_FLUSH = '1'
        $procs = @{}
        # (this PC's CPU through the case, every 2 s: 3-4 games on one PC can run out of it, and a game held back by its
        # own PC says nothing about network play; the owner's point, 2026-11-27. Over $BusyCpu on average: its speed and
        # stepping aside are not judged, said so)
        $cpuStop = Join-Path $env:TEMP "net-cases-cpu-$PID.stop"
        Remove-Item $cpuStop -ErrorAction SilentlyContinue
        $cpuJob = Start-Job -ArgumentList $cpuStop -ScriptBlock {
            param($stop)
            $s = @()
            while (-not (Test-Path $stop)) {
                $s += (Get-CimInstance Win32_Processor | Measure-Object LoadPercentage -Average).Average
                Start-Sleep -Seconds 2
            }
            $s
        }
        $started = Get-Date
        $seed = 300
        foreach ($m in ($def.m | Sort-Object { $_.at })) {
            $wait = $m.at - ((Get-Date) - $started).TotalSeconds
            if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
            $seats = if ($def.seats) { $def.seats } else { 4 }
            $role = if ($m.name -eq 'host') { @('--net-host', $game, '--seats', "$seats") + $(if ($def.wait) { @() } else { @('--net-start-alone') }) }
                    elseif ($m.watch) { @('--net-join', $game, '--net-spectate') }
                    else { @('--net-join', $game, '--net-catch-up') }
            $seed++
            $saved = @{}
            foreach ($k in $m.env.Keys) { $saved[$k] = [Environment]::GetEnvironmentVariable($k); Set-Item "Env:$k" $m.env[$k] }
            $botopt = if ($m.watch) { @() } else { @('--bot', "$seed") }
            $rbopt = if ($m.watch) { @() } else { @('--net-rollback', '12') } # (a spectator runs on inputs all in: no rollback)
            # (a crash: its report and dump in build/net-cases/crash-CASE-MACHINE, said by the checks)
            $env:GAMERUN_CRASH_DIR = Join-Path (Resolve-Path $out).Path "crash-$tag-$($m.name)"
            Remove-Item -Recurse -Force $env:GAMERUN_CRASH_DIR -ErrorAction SilentlyContinue
            $procs[$m.name] = Start-Process $exe -ArgumentList ($common + $rbopt + $role + $botopt + $m.opts) `
                -RedirectStandardOutput "$out/$tag-$($m.name).txt" -RedirectStandardError "$out/$tag-$($m.name).err" -NoNewWindow -PassThru
            foreach ($k in $m.env.Keys) { if ($null -eq $saved[$k]) { Remove-Item "Env:$k" -ErrorAction SilentlyContinue } else { Set-Item "Env:$k" $saved[$k] } }
        }
        # (the kills: a machine stopped without a word at its second)
        foreach ($m in ($def.m | Where-Object { $_.kill } | Sort-Object { $_.kill })) {
            $wait = $m.kill - ((Get-Date) - $started).TotalSeconds
            if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
            Stop-Process -Id $procs[$m.name].Id -Force -ErrorAction SilentlyContinue
        }
        # (every machine's end: the game's frames at its pace, a minute and a half more for joins and catching up; a
        # room that closes (g8) ends at once)
        $limit = $started.AddSeconds($(if ($def.ends) { 60 } else { $Frames / $fps + 90 }))
        $stuck = @()
        foreach ($k in @($procs.Keys)) {
            $left = [Math]::Max(1, ($limit - (Get-Date)).TotalMilliseconds)
            if (-not $procs[$k].WaitForExit([int]$left)) { Stop-Process -Id $procs[$k].Id -Force -ErrorAction SilentlyContinue; $stuck += $k }
        }
        New-Item -ItemType File $cpuStop -Force | Out-Null
        $cpu = @(Receive-Job $cpuJob -Wait -AutoRemoveJob)
        Remove-Item $cpuStop -ErrorAction SilentlyContinue
        $cpuAvg = if ($cpu.Count) { [Math]::Round(($cpu | Measure-Object -Average).Average) } else { 0 }
        $busy = $cpuAvg -ge $BusyCpu
        # (four games on this one PC: each its game, network and side-run threads (up to 3 workers a game), more than the
        # PC's 12 threads, which the sampled CPU averages away: the same build ran g29o at 52 and at 57. Speed not judged
        # there (the internet tests, a PC each, judge it); everything else is. The owner's point, 2026-11-27)
        $players = @($def.m | Where-Object { -not $_.watch }).Count
        $busyWhy = "this PC busy ($cpuAvg% CPU)"
        if ($players -ge 4) { $busy = $true; $busyWhy = "$players games on this one PC" }
        # The checks
        $why = @()
        $notes = @()
        foreach ($m in $def.m) {
            $file = "$out/$tag-$($m.name).txt"
            $text = Get-Content $file -ErrorAction SilentlyContinue
            $crash = Get-ChildItem (Join-Path $out "crash-$tag-$($m.name)") -Filter 'crash-*.txt' -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($crash) { $why += "$($m.name): CRASHED: $((Get-Content $crash.FullName -TotalCount 1)) ($($crash.FullName))" }
            if ($m.leaves) { continue } # (a machine that left on purpose: the others' view of it is what's checked)
            if ($def.ends) { # (the host gone before the start: the room closed (each left saying why), or, the host vanished,
                             # taken over by another (Session's host change): its lobby waits for seats, as the window's does)
                if (-not ($text | Select-String 'room is closed|closed the room|the game didn.t start|this machine hosts the room now|hosts the room now' -Quiet)) {
                    $why += "$($m.name): neither saw the room close nor a new host take it"
                }
                continue
            }
            if ($stuck -contains $m.name) { $why += "$($m.name): still running at its time (stood still or held)" }
            $d = $text | Select-String 'Network: (\d+) hash checks differed' | Select-Object -Last 1
            if (-not $d) { $why += "$($m.name): never finished (no hash count)"; continue }
            if ([int]$d.Matches[0].Groups[1].Value -ne 0) { $why += "$($m.name): $($d.Line.Trim())" }
            $w = $text | Select-String 'the longest a frame waited for inputs: (\d+) ms' | Select-Object -Last 1
            if ($w -and [int]$w.Matches[0].Groups[1].Value -gt 1000) { $why += "$($m.name): waited $($w.Matches[0].Groups[1].Value) ms for inputs" }
            if (-not $m.aside -and ($text | Select-String 'stepping aside after frame' -Quiet)) {
                if ($busy) { $notes += "$($m.name): stepped aside, $($busyWhy): not judged" } else { $why += "$($m.name): stepped aside (not wanted here)" }
            }
            if ($m.watch) {
                if (-not ($text | Select-String 'watching \d cabinets|the game in progress\): the host let us in|watching .* the host let us in' -Quiet)) { $why += "$($m.name): never watched" }
            } elseif ($m.name -ne 'host' -and -not ($text | Select-String 'seat \d taken from frame|playing seat' -Quiet)) { $why += "$($m.name): never took a seat" }
            if ($text | Select-String 'no state of it came|stood still' -Quiet) { $why += "$($m.name): $((($text | Select-String 'no state of it came|stood still' | Select-Object -First 1).Line).Trim())" }
            if ($text | Select-String 'bytes differ \(real/made\)' -Quiet) { $why += "$($m.name): made packets differed from real ones (node check)" }
            if ($def.want -and $def.want[$m.name] -and -not ($def.want_one -and $mode -ne 'o') -and -not ($text | Select-String $def.want[$m.name] -Quiet)) { $why += "$($m.name): no '$($def.want[$m.name])'" }
            # Limits (the owner's: "not slowing the game down" measured, 2026-11-27). Its pace: a player not slowed on
            # purpose, not the far one, keeps the arcade's speed (57.52 a second) within $MinFps (one PC, 3-4 machines
            # with bots: 56.5-57.0 measured).
            # Judged as two things (2026-11-28): its steady speed, the median of each 300 frames' own (gamerun's "Pace
            # steady"), and its longest pause (a join, a shadow's load, a host change: short ones are the design, a long one
            # isn't). The whole run's average mixed the two: a case with many joins failed on a few pauses at 57.3 steady.
            $isFar = $m.env.ContainsKey('SPIKEOUT_TEST_LATENCY')
            $steady = $text | Select-String 'Pace steady: each 300 frames. speed: median ([\d.]+) a second' | Select-Object -Last 1
            $gapLine = $text | Select-String 'Pace: .* the longest gap (\d+) ms' | Select-Object -Last 1
            $minFps = if ($def.minfps) { $def.minfps } else { $MinFps }
            if ($steady -and -not $m.aside -and -not $isFar -and [double]$steady.Matches[0].Groups[1].Value -lt $minFps) {
                if ($busy) { $notes += "$($m.name): steady $($steady.Matches[0].Groups[1].Value) frames a second, $($busyWhy): not judged" }
                else { $why += "$($m.name): steady speed $($steady.Matches[0].Groups[1].Value) frames a second (under $minFps)" }
            }
            if ($gapLine -and -not $m.aside -and -not $isFar -and [int]$gapLine.Matches[0].Groups[1].Value -gt $MaxPauseMs) {
                if ($busy) { $notes += "$($m.name): a pause of $($gapLine.Matches[0].Groups[1].Value) ms, $($busyWhy): not judged" }
                else { $why += "$($m.name): a pause of $($gapLine.Matches[0].Groups[1].Value) ms (over $MaxPauseMs)" }
            }
            # The slowed one (-Aside): it stepped aside, and took its seat back by itself afterwards.
            if ($m.aside) {
                $aside = $text | Select-String 'stepped aside at frame (\d+)' | Select-Object -First 1
                if (-not $aside) { $why += "$($m.name): slowed, but never stepped aside" }
                else {
                    $at = [uint64]$aside.Matches[0].Groups[1].Value
                    $back = $text | Select-String 'seat \d+ taken from frame (\d+)' | Where-Object { [uint64]$_.Matches[0].Groups[1].Value -gt $at } | Select-Object -First 1
                    if (-not $back) { $why += "$($m.name): stepped aside at $at, never took its seat back" }
                }
            }
        }
        # The far player (SPIKEOUT_TEST_LATENCY): its delay and lead together above every near player's delay (it pays its
        # own lag, by running ahead first: docs/room-timing.md; delay alone was the wrong test), and theirs at most their base
        # (3 frames: the floor that keeps rollbacks rare), as the host's last timing plan has them (seats by joining order)
        $farIdx = @($def.m | Sort-Object { $_.at } | ForEach-Object { $_.env.ContainsKey('SPIKEOUT_TEST_LATENCY') }).IndexOf($true)
        $hostText = Get-Content "$out/$tag-host.txt" -ErrorAction SilentlyContinue
        $plan = $hostText | Select-String "room's timing plan" | Select-Object -Last 1
        $farLeaves = @($def.m | Sort-Object { $_.at } | Where-Object { $_.env.ContainsKey('SPIKEOUT_TEST_LATENCY') -and $_.leaves }).Count -gt 0
        if ($farLeaves) { # (the far one leaving on purpose (g23l): the last plan from before anyone left)
            $leftAt = ($hostText | Select-String ' left$' | Select-Object -First 1).LineNumber
            if ($leftAt) { $plan = $hostText | Select-String "room's timing plan \d" | Where-Object { $_.LineNumber -lt $leftAt } | Select-Object -Last 1 }
        }
        if ($farIdx -ge 0 -and $plan -and -not ($def.m | Where-Object { $_.name -eq 'host' -and $_.leaves })) {
            $delays = @{}; $aheads = @{}
            foreach ($x in [regex]::Matches($plan.Line, 'seat (\d+) delay (\d+) ahead (\d+)')) {
                $delays[[int]$x.Groups[1].Value] = [int]$x.Groups[2].Value; $aheads[[int]$x.Groups[1].Value] = [int]$x.Groups[3].Value
            }
            $farSeat = $farIdx + 1
            $near = @($delays.Keys | Where-Object { $_ -ne $farSeat -and $_ -le @($def.m).Count })
            foreach ($s in $near) {
                if ($delays[$s] -gt 3) { $why += "seat ${s}: delay $($delays[$s]) beside a far player (over its base, 3)" }
                # (the far one pays its own lag: its delay plus how far its game runs ahead, docs/room-timing.md)
                if ($delays.ContainsKey($farSeat) -and $delays[$farSeat] + $aheads[$farSeat] -le $delays[$s]) { $why += "far seat ${farSeat}: delay $($delays[$farSeat]) + ahead $($aheads[$farSeat]), not above near seat $s's delay $($delays[$s])" }
            }
        }
        if ($why) { "$tag : FAILED (CPU $cpuAvg%)"; $why | ForEach-Object { "    $_" }; $failed += $tag }
        else { "$tag : passed (CPU $cpuAvg%)" }
        $notes | ForEach-Object { "    note: $_" }
    }
}
Remove-Item Env:GAMERUN_FLUSH -ErrorAction SilentlyContinue
if ($failed) { "FAILED: $($failed -join ', ')"; exit 1 }
'all passed'
