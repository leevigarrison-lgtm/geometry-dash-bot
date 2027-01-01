#pragma once

// Developer runs started from the command line. See main.cpp for the options.
namespace gdbot {
bool autoRecording();   // record physics instead of verifying the scan
float autoSpeed();
int autoSeed();
void openNextLevel();   // next level in the list, or exit when done
}
