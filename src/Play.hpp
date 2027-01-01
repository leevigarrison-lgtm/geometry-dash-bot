#pragma once
#include "Scan.hpp"

// Finds a route through the level and plays it with the player's real button input.
namespace gdbot {
void startPlaying(PlayLayer* layer, LevelScan const& scan);
}
