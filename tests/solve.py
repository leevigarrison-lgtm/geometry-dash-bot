"""Runs the pathfinder on scanned levels, outside the game.

Usage: python tests/solve.py <solve.exe> <folder with scans> <level id> [<level id> ...]
"""
import os, subprocess, sys, tempfile
from compare import load_scan, write_level

exe, data, levels = os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3:]
for level in levels:
    scan = load_scan(data, level)
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'level.txt')
        write_level(scan, path)
        end = max(o['x'] for o in scan['objects'])
        print(f"== {scan['level_name']}", flush=True)
        subprocess.run([exe, path, str(end)])
