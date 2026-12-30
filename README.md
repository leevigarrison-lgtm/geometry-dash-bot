# geometry-dash-bot

A Geometry Dash mod that will work out whether a level is possible and then play it.
It searches for a route by simulating many paths, so no machine learning is needed.

**Status:** the level scanner works. The simulator and pathfinder are not built yet.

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
