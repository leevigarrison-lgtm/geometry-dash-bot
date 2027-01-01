#pragma once

// Developer runs started from the command line. See main.cpp for the options.
namespace gdbot {
bool autoRecording();   // record physics instead of verifying the scan
bool autoPlaying();     // find a route and play it, with deaths switched on
int autoSkip();         // press to leave out on purpose, -1 for none
float autoSpeed();
int autoSeed();
void openNextLevel();   // next level in the list, or exit when done
}
