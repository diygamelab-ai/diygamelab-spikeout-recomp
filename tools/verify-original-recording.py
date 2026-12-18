#!/usr/bin/env python3
"""Compare writer, pruning, recording and error-snapshot code with the exact official v0.2.1 tag."""
from pathlib import Path
import subprocess
import re

root = Path(__file__).resolve().parents[1]
def original(file):
    return subprocess.check_output(['git', 'show', '877a07fb4fd1be55830db2f4d6c634e2f6ca57eb:' + file], cwd=root, text=True)
def section(s, start, end):
    begin = s.index(start)
    return s[begin:s.index(end, begin)]
def normalized(s):
    return re.sub(r'\s+', ' ', s).strip()
def same(label, file, start, end):
    a = section(original(file), start, end)
    b = section((root / file).read_text(), start, end)
    assert normalized(a) == normalized(b), label + ' differs from official v0.2.1'
    print(label + ': identical to official v0.2.1')
same('Network Writer', 'tools/net_record.hpp', 'class Writer {', '};\n\n')
same('Original pruning', 'tools/net_record.hpp', 'inline void prune(', '\n}\n')
same('Network recording lifecycle', 'tools/spikeout.cpp', '            // The game recorded (tools/net_record.hpp):', '            // The game\'s own "Communication error"')
same('Communication error snapshot', 'tools/spikeout.cpp', 'shared.linked.path = "comm-error.state";', 'shared.linked.capture_frame = frame + 2;')
for file in ['tools/report_lock.hpp', 'tools/problem_report.hpp', 'tools/problem_limits.hpp']:
    assert original(file) == (root / file).read_text(), file + ' changed'
    print(file + ': byte-identical to official v0.2.1')
