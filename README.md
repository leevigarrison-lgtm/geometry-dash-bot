# geometry-dash-bot

A Geometry Dash mod that will work out whether a level is possible and then play it.
It searches for a route by simulating many paths, so no machine learning is needed.

**Status:** the bot completes the first seven main levels, Stereo Madness to Jumper, with no help.
It can play cube and ship sections. Other game modes are not covered yet.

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

## Simulator

`src/sim` reproduces the cube's and ship's physics without the game, one step (1/240 s) at a
time.

It was checked by recording the real game on seven main levels (Stereo Madness to Jumper)
and replaying the same inputs in the simulator:

| | Steps | Movement mismatches | Steps with a death | Predicted | False deaths |
|---|---|---|---|---|---|
| Recordings used to work out the rules | 1,249,379 | 0 | 257,155 | 257,155 | 0 |
| New recordings, simulator unchanged | 303,660 | 0 | 71,202 | 71,202 | 0 |

220,034 of those steps are ship flight, some of it with flipped gravity. Positions agree to
within 0.0001 units. Most steps come from runs that ignore deaths, so that the recordings
reach the end of each level. The new recordings cover Polargeist, Can't Let Go and Jumper.

Covered: cube and ship, blocks, hazards, yellow and pink pads, yellow orbs, gravity pads and
portals. Only at normal size and normal speed.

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

Random inputs rarely reach the ship sections. `tests/inputs.py` plans inputs that do; put its
output in the `inputs/` folder of the mod's save folder before recording.

## Pathfinder

`src/sim/Pathfinder.cpp` advances many simulated paths together, one step at a time. At each
step every path tries both holding and releasing. Paths that die are dropped, near-identical
ones are merged, and up to 2,000 varied ones are kept (more if they all die). From the paths
that reach the goal it takes the one with the fewest presses and shortest holds, then moves
each cube press towards the middle of the time window in which it works.

Turn on **Play levels** in the mod's settings to use it. The route is drawn in the level:
white is the path, yellow is where the button is held. Runs by the bot use the game's test
mode so they do not count as progress. If the route ends at a portal to a mode that is not
covered, you get control back there.

Results in the real game, with deaths on and the game itself deciding when a level is
complete. Search times are from the development PC:

| Level | Search | Presses | Completed |
|---|---|---|---|
| Stereo Madness | 37 s | 93 | 3 of 3 |
| Back On Track | 23 s | 94 | 3 of 3 |
| Polargeist | 26 s | 119 | 3 of 3 |
| Dry Out | 27 s | 99 | 3 of 3 |
| Base After Base | 31 s | 104 | 3 of 3 |
| Can't Let Go | 23 s | 97 | 3 of 3 |
| Jumper | 40 s | 115 | 3 of 3 |

The player stayed within 0.0001 units of the simulated path. These runs include forced
freezes of up to 0.45 s at random moments. As a control, leaving out one press in Stereo
Madness killed the player in three of three runs, both for a cube press and a ship press.

Long freezes used to break some runs. The game nudges the cube sideways on some landings, by
an amount that depends on where the block is drawn, and blocks slide into place as they enter
the screen. While the bot plays, a freeze now slows the game down instead of skipping ahead.

Limits: routes are made for the bot, not for people. Some presses only work within 4 ms, which
does not mean the level needs that. "No route found" is not proof that a level is impossible,
because similar paths are merged and some are dropped. Coins are ignored.

To repeat the test, start the game with `auto-levels` (see above) and
`--geode:leevigarrison-lgtm.geometry-dash-bot.auto-play`. In the same way, `auto-runs=5`
sets the number of runs, `auto-lag` adds freezes and `auto-skip=11` leaves out a press.

To search without the game, build `tests/solve.cpp` with the two files in
`src/sim` and run `python tests/solve.py solve.exe <folder with scans> 1 2`.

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
