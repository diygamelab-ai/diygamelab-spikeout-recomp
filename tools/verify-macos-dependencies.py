#!/usr/bin/env python3
"""Fail packaging if a Mac binary depends on libraries outside macOS or its app."""
import pathlib,subprocess,sys
app=pathlib.Path(sys.argv[1]).resolve()
exe=app/'Contents/MacOS/spikeout'
checked=[]
helpers = [exe.parent/'ffmpeg'] if (exe.parent/'ffmpeg').exists() else []
for binary in [exe,*helpers,*sorted((app/'Contents/Frameworks').glob('*.dylib'))]:
    lines=subprocess.check_output(['/usr/bin/otool','-L',str(binary)],text=True).splitlines()[1:]
    for line in lines:
        dependency=line.strip().split(' (',1)[0]
        if dependency.startswith(('/usr/lib/','/System/Library/')):continue
        if dependency.startswith('@executable_path/'):
            target=exe.parent/dependency.removeprefix('@executable_path/')
        elif dependency.startswith('@loader_path/'):
            target=binary.parent/dependency.removeprefix('@loader_path/')
        else:raise SystemExit(f'Unbundled dependency: {binary.name}: {dependency}. Build this library statically or bundle it explicitly before signing.')
        if not target.is_file() or not target.resolve().is_relative_to(app):
            raise SystemExit(f'Missing bundled dependency: {dependency}')
    checked.append(binary.name)
print('macOS dependencies verified:',', '.join(checked))
