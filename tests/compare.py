"""Converts a scan and a recording to plain text and runs compare.exe on them.

Usage: python tests/compare.py <compare.exe> <data folder> <level id> [<level id> ...]
"""
import csv, glob, json, os, subprocess, sys, tempfile

KINDS = {'solid': 0, 'hazard': 1, 'animated_hazard': 1, 'yellow_pad': 2, 'gravity_pad': 3,
         'gravity_portal_normal': 4, 'gravity_portal_inverse': 5, 'yellow_orb': 8, 'ship_portal': 9, 'cube_portal': 10, 'pink_pad': 11}
IGNORED = {'secret_coin', 'user_coin', 'solo_portal', 'size_portal_normal', 'mirror_portal_on',
           'mirror_portal_off', 'collectible'}
COLUMNS = ['attempt', 'step', 'hold', 'node_x', 'node_y', 'vy', 'ground', 'flipped', 'mode', 'died']


def kind(name):
    if name in KINDS: return KINDS[name]
    return 6 if name.endswith('_portal') else 7


def load_scan(data, level):
    return json.load(open(glob.glob(os.path.join(data, f'{level}-*.json'))[0]))


def write_level(scan, path):
    with open(path, 'w') as f:
        for o in scan['objects']:
            if o['type'] in IGNORED: continue
            r = o.get('radius', 0)
            x, y, w, h = o.get('box', [o['x'] - r, o['y'] - r, 2 * r, 2 * r])
            code = kind(o['type'])
            if 'corners' in o:  # rotated hitboxes are not covered yet: flag their whole area
                xs, ys = zip(*o['corners'])
                x, y, w, h, code = min(xs), min(ys), max(xs) - min(xs), max(ys) - min(ys), 7
            print(code, o['id'], o['x'], o['y'], x, y, x + w, y + h, r, o['uid'], file=f)


def main():
    exe, data, levels = os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3:]
    failed = False
    for level in levels:
        scan = load_scan(data, level)
        with tempfile.TemporaryDirectory() as folder:
            objects, rows = os.path.join(folder, 'level.txt'), os.path.join(folder, 'rows.txt')
            write_level(scan, objects)
            with open(rows, 'w') as f:
                for row in csv.DictReader(open(os.path.join(data, f'{level}.csv'))):
                    print(*(row[c] for c in COLUMNS), file=f)
            print(f"== {scan['level_name']}", flush=True)
            failed |= subprocess.run([exe, objects, rows]).returncode != 0
    sys.exit(failed)


if __name__ == '__main__':
    main()
