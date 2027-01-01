// Searches a level written by tests/solve.py and prints the route.
#include "../src/sim/Pathfinder.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace gdbot::sim;

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    Level level = loadLevel(argv[1]);
    SearchOptions options;
    options.endX = static_cast<float>(std::atof(argv[2]));
    auto start = std::chrono::steady_clock::now();
    auto route = findRoute(level, options);
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (!route.found) {
        std::printf("  no route found (%s) | furthest x %.0f | %.1fM steps in %.2f s\n",
            route.exhaustive ? "every distinct path tried" : "search limit reached", route.furthestX, route.simulated / 1e6, seconds);
        return 1;
    }
    auto states = playRoute(level, route.presses, options);
    int tightest = 1000;
    for (auto const& p : route.presses) if (p.windowSize) tightest = std::min(tightest, p.windowSize);
    std::printf("  route found | %zu presses | %d steps | ends at x %.0f (%s) | tightest cube press %d steps (%.0f ms) | %.1fM steps in %.2f s\n",
        route.presses.size(), route.steps, states.back().x, states.back().left ? "portal" : "end", tightest, tightest / 0.24, route.simulated / 1e6, seconds);
    for (auto const& p : route.presses) std::printf(" %d-%d(%d)", p.start, p.end, p.windowSize);
    std::printf("\n");
}
