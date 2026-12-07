# The continue screen's character pick on a made cabinet (one board, no network): the link header's +37.
#
# On a continue (game_flags 0x40, paid under the countdown's 639) the game opens a pick of 4 (continue_pick_step,
# 0x4B818): left/right move continue_choice (0x106242), sent each frame in the link header at +37, the cabinet's
# own; the pick ends with a button or at the time out. A one-board player's PC makes the other cabinets by side
# runs from their buttons, so the header it makes must carry the remote player's pick the same as the real one.
#
# From the two-player state at the gate (build/linkstudy/joined-6250.state): every TIME set to 30 frames at 6300 on
# both boards (the continue countdown from ~6331), board 1 pays a continue (coin 6540, start 6600) and moves the pick
# left and right every 37 frames to 7300 (a pick every press, 6641-7233; picked at 7240 by the time out). Board 1
# made by side runs from 6400, board 0 staying: tools/onepc-diff.ps1 compares board 0's RAM (its copy of board
# 1's header among it) each frame against both boards whole.
#
# With the rules (the default, as a one-board PC runs): board 1 off play is run whole (a shadow), the pick its own code.
# -SideRunsOnly: no rules, board 1 made by side runs all along: the made header itself carries the pick.
#
#   tools/onepc-continue-pick.ps1 [-Exe build\gamerun.exe] [-State FILE] [-Frames 7600] [-SideRunsOnly]
param([string]$Exe = "build\gamerun.exe", [string]$State = "Z:\Emu\spikeout-recomp\build\linkstudy\joined-6250.state",
      [int]$Frames = 7600, [switch]$NoShadows, [switch]$SideRunsOnly)
$root = Split-Path $PSScriptRoot
Set-Location $root
$extra = @()
foreach ($b in 0..1) { foreach ($t in 0..3) {
    $a = 0x1062B0 + 2 * $t # (game_timer1-4: each player's TIME, frames)
    $extra += @('--poke', ('{0}:{1:X}=00@6300' -f $b, $a), '--poke', ('{0}:{1:X}=1E@6300' -f $b, ($a + 1)))
} }
$extra += @('--press', '1:coin@6540:6', '--press', '1:start@6600:6')
$i = 0
for ($f = 6640; $f -lt 7300; $f += 37) {
    $d = if (($i % 6) -lt 3) { 'right' } else { 'left' }
    $extra += @('--press', "1:${d}@${f}:3")
    ++$i
}
$diff = @{ State = $State; Boards = 2; Stays = 0; MadeBoard = 1; From = 6400; Frames = $Frames; NoBot = $true; Exe = $Exe;
           Extra = $extra; Out = "build\onepc-continue-pick" }
if ($NoShadows) { $diff.NoShadows = $true }
if ($SideRunsOnly) { $diff.OneBoard = @("--one-board-lookahead", "60"); $diff.Out = "build\onepc-continue-pick-side" }
& "$PSScriptRoot\onepc-diff.ps1" @diff
exit $LASTEXITCODE
