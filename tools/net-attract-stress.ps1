# Many rooms at once with everyone out of play (attract): pairs of gamerun machines on one board with rollback, bots
# from power-on, --frames each. A room standing still (a "waited 10 s" in any log) stops the run: every machine's
# threads' stacks are written (gdb, the build's debug info) beside the logs. Found the stalls of 2026-11-27 (one in
# 6-20 rooms then; none in 30 after the fixes, docs/slow-players.md step 5).
#
#   tools/net-attract-stress.ps1 [-Pairs 6] [-Rounds 1] [-Frames 2500] [-Exe build\gamerun.exe]
#
# Outputs: build/net-attract-stress/ROUND-PAIR/host.txt, p2.txt; stacks.txt when a room stood still.
param([int]$Pairs = 6, [int]$Rounds = 1, [int]$Frames = 2500, [string]$Exe = 'build\gamerun.exe')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Set-Location $root
$roms = if (Test-Path 'build/roms/spikeofe') { (Resolve-Path 'build/roms/spikeofe').Path } else { 'Z:\Emu\spikeout-recomp\build\roms\spikeofe' }
$exe = (Resolve-Path $Exe).Path
$out = (New-Item -ItemType Directory -Force 'build/net-attract-stress').FullName
$env:GAMERUN_FLUSH = '1'
$common = @($roms, '--no-sound', '--no-2d', '--pace', '--net-rollback', '12', '--input-delay', 'auto', '--frames', "$Frames",
            '--blocks', '999999999999', '--net-one-board', '1')
$stalls = 0
foreach ($round in 1..$Rounds) {
    $procs = [ordered]@{}
    foreach ($k in 1..$Pairs) {
        $d = "$out\r$round-$k"; New-Item -ItemType Directory -Force $d | Out-Null; Remove-Item "$d\*" -ErrorAction SilentlyContinue
        $procs["r$round-$k host"] = Start-Process $exe -ArgumentList ($common + @('--net-host', "st$round-$k-$PID", '--seats', '2',
            '--net-start-alone', '--bot', "$(400 + $k)")) -RedirectStandardOutput "$d\host.txt" -RedirectStandardError "$d\host.err" -NoNewWindow -PassThru
    }
    Start-Sleep 4
    foreach ($k in 1..$Pairs) {
        $d = "$out\r$round-$k"
        $procs["r$round-$k p2"] = Start-Process $exe -ArgumentList ($common + @('--net-join', "st$round-$k-$PID", '--net-catch-up',
            '--bot', "$(500 + $k)")) -RedirectStandardOutput "$d\p2.txt" -RedirectStandardError "$d\p2.err" -NoNewWindow -PassThru
    }
    $limit = (Get-Date).AddSeconds($Frames / 57.52 + 60)
    while ((Get-Date) -lt $limit -and ($procs.Values | Where-Object { -not $_.HasExited })) {
        Start-Sleep 3
        $hit = Select-String "$out\r$round-*\*.txt" -Pattern 'waited 10 s for' -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $hit) { continue }
        $stalls++
        "round ${round}: STALL in $($hit.Path): $($hit.Line)"
        $stacks = "$(Split-Path $hit.Path)\stacks.txt"
        foreach ($name in $procs.Keys) {
            $p = $procs[$name]
            if ($p.HasExited) { continue }
            "===== $name pid $($p.Id)" | Add-Content $stacks
            & gdb -p $p.Id -batch -ex 'thread apply all bt 30' 2>&1 | Select-String -Pattern '^#|^Thread' | ForEach-Object { $_.Line } | Add-Content $stacks
        }
        "  stacks: $stacks"
        break
    }
    $procs.Values | Where-Object { -not $_.HasExited } | ForEach-Object { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue }
    foreach ($k in 1..$Pairs) {
        foreach ($n in 'host', 'p2') {
            $t = Get-Content "$out\r$round-$k\$n.txt" -ErrorAction SilentlyContinue
            $d = ($t | Select-String 'Network: (\d+) hash checks differed' | Select-Object -Last 1)
            if (-not $d -or [int]$d.Matches[0].Groups[1].Value -ne 0) { "round $round pair $k $n : $(if ($d) { $d.Line } else { 'never finished' })"; $stalls++ }
        }
    }
    if ($stalls) { break }
    "round ${round}: $Pairs rooms, none stood still, every machine 0 hash checks differed"
}
Remove-Item Env:GAMERUN_FLUSH -ErrorAction SilentlyContinue
if ($stalls) { 'FAILED'; exit 1 }
'all passed'
exit 0 # (not the last process's exit code: a caller reading $LASTEXITCODE saw 1 after a pass, 2026-12-07)
