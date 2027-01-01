#pragma once
#include "CubeSim.hpp"
#include <atomic>

// Finds inputs that take the cube from the start to the first exit portal or the end
// of the level. Many paths advance together, one physics step at a time.
namespace gdbot::sim {

struct Press {
    int start = 0;      // step on which the button goes down
    int end = 0;        // step on which it is released
    int windowSize = 0; // how many start steps work with the other presses unchanged, 0 for the ship
};

struct Route {
    bool found = false;
    bool exhaustive = true;  // no path was dropped to save time, apart from near-duplicates
    std::vector<Press> presses;
    int steps = 0;           // steps until the exit
    float furthestX = 0;     // how far the best path got
    long long simulated = 0; // physics steps simulated
};

struct SearchOptions {
    float endX = 0;       // success when the player gets this far; exits also count
    int maxPaths = 2000;  // paths kept per step; grows when the search gets stuck
    int maxSteps = 60000;
    std::atomic<bool> const* cancel = nullptr; // set to true to stop early
};

Route findRoute(Level const& level, SearchOptions const& options);

// Plays a route from the start. Returns the state at each step, ending at the exit,
// the end of the level, or the step that kills the player.
std::vector<State> playRoute(Level const& level, std::vector<Press> const& presses, SearchOptions const& options);

}
