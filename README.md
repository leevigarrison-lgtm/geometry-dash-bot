# geometry-dash-bot

A Geometry Dash mod that will work out whether a level is possible and then play it.
It searches for a route by simulating many paths, so no machine learning is needed.

**Status:** the level scanner and the cube simulator work. The pathfinder is not built yet.

## What the scanner does

When a level opens, the mod:

- records every hitbox (box, rotated box or circle), object type and group
- records every trigger and its main settings
- compares the result with the level's own data
- draws the scanned hitboxes over the level: red for hazards, blue for solids,
  green for everything else, magenta for unknown types
- saves the scan as JSON in the mod's save folder, under `scans/`

## Accuracy

Verify mode ignores deaths and compares each hazard the game reports with the scan.
Results for the main levels that were played through to the end:

| Level | Hazard touches reported | Explained by the scan |
|---|---|---|
| Stereo Madness | 2,320 | 2,320 |
| Polargeist | 3,444 | 3,444 |
| Base After Base | 3,265 | 3,265 |
| Jumper | 1,930 | 1,930 |
| Time Machine | 5,128 | 5,128 |
| xStep | 162 | 162 |
| Clutterfunk | 723 | 723 |

The scan also never predicted a hazard touch that the game did not report.

Not tested yet: rotated hitboxes, slopes, moving or toggled objects, dual mode and
platformer levels. The hitboxes are a snapshot from the start of the level. Objects
in a group targeted by a known motion or toggle trigger are marked `can_change`.
Slopes are stored as their bounding box plus the game's raw direction value.

## Cube simulator

`src/sim` reproduces the cube's physics without the game, one step (1/240 s) at a time.
It runs about 6.8 million steps per second on one core of the development PC.

It was checked by recording the real game with random inputs on seven main levels
(Stereo Madness to Jumper) and replaying the same inputs in the simulator:

| | Real game | Simulator |
|---|---|---|
| Steps compared | 702,144 | 0 movement mismatches |
| Steps with a death | 143,919 | 143,919 predicted, 0 false |

Positions agree to within 0.0001 units. Most steps come from runs that ignore deaths, so
that the recordings reach the end of each level. The rules were worked out from some of
these recordings. In the last test on new inputs, four of five levels matched at once and
Jumper showed one missing rule (falling through the floor with flipped gravity), which
was then added.

Covered: blocks, hazards, yellow pads and orbs, gravity pads and portals, the height limit,
and the small sideways snap between blocks. Only at normal size and normal speed.

Not covered: other pads and orbs, mini size, speed changes, slopes, moving objects, dual
mode, platformer levels and all other game modes. The simulator flags objects it does not
cover instead of guessing.

### Repeating the check

Start the game with these options to record levels 1 and 2, silently and at 5x speed:

```
--geode:leevigarrison-lgtm.geometry-dash-bot.auto-levels=1,2
--geode:leevigarrison-lgtm.geometry-dash-bot.auto-speed=5
--geode:leevigarrison-lgtm.geometry-dash-bot.auto-record
```

Copy the files from `records/` and `scans/` in the mod's save folder into one folder, then:

```
cl /std:c++20 /O2 /EHsc tests/compare.cpp src/sim/CubeSim.cpp /Fe:compare.exe
python tests/compare.py compare.exe <folder> 1 2
```

## Building (Windows)

Needs Geometry Dash 2.2091, the Geode SDK 6.2.0, the Geode CLI, CMake 3.29+ and
MSVC 19.44+ or Clang 19+. Set `GEODE_SDK` to the SDK folder, then run:

```
geode build
```

With MSVC 19.44, SDK 6.2.0 fails to compile until `constexpr` is removed from the
four `FileError` constructors in `loader/include/Geode/utils/file.hpp`.

Geode's installer removes a standalone Mega Hack install (`hackpro.dll`), so back
that up or use a separate copy of the game.

## Fair play

This is for practice and level testing. Don't submit the bot's completions as your own.
