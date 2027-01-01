"""Plans inputs for recordings that go through ship sections.

Usage: python tests/inputs.py <inputs.exe> <folder with scans> <output folder> <seed> <level id> [<level id> ...]
Put the output in the "inputs" folder of the mod's save folder before recording.
"""
import os, subprocess, sys, tempfile
from compare import load_scan, write_level

exe, data, out, seed, levels = os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5:]
os.makedirs(out, exist_ok=True)
for level in levels:
    scan = load_scan(data, level)
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'level.txt')
        write_level(scan, path)
        end = max(o['x'] for o in scan['objects'])
        print(f"== {scan['level_name']}", flush=True)
        subprocess.run([exe, path, str(end), seed, '5', os.path.join(out, f'{level}.txt')], check=True)
