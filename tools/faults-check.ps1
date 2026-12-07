# Each machine's faults (tools/faults.hpp: a board failed, rollback refusing to go back), from its output: one line a
# machine with any, nothing when none. Every test suite calls it on its machines' outputs and fails a case with a line
# (2026-12-04: said on stderr only before and never read; a machine stopped at frame 4103 of 9000 passed).
#
#   $faults = & tools/faults-check.ps1 -Files a.txt, b.txt [-Name case]
param([string[]]$Files, [string]$Name = '')
foreach ($f in $Files) {
    if (-not (Test-Path $f)) { continue }
    $line = Select-String -Path $f -Pattern '^Faults: [1-9]' | Select-Object -Last 1
    if ($line) { "$(if ($Name) { "$Name : " })FAULT in $(Split-Path $f -Leaf): $($line.Line.Trim())" }
}
