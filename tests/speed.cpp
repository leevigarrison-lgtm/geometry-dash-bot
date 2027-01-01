// Measures how many physics steps per second one core can simulate.
#include "../src/sim/CubeSim.hpp"
#include <chrono>
#include <cstdio>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    auto level = gdbot::sim::loadLevel(argv[1]);
    long steps = 0;
    float total = 0;
    auto start = std::chrono::steady_clock::now();
    for (int run = 0; run < 400; ++run) {
        gdbot::sim::State s;
        for (int i = 0; i < 9000; ++i, ++steps) level.step(s, (i + run * 7) % 160 < 40, true);
        total += s.x;
    }
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%.1f million steps per second (checksum %.0f)\n", steps / seconds / 1e6, total);
}
