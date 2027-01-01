// Plans button inputs for recordings: random in cube sections, and varied flying in ship
// sections. Keeps the attempts that go through the most ship and cube portals.
#include "../src/sim/CubeSim.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace gdbot::sim;

struct Attempt {
    std::vector<int> toggles;
    int switches = 0;
};

static Attempt plan(Level const& level, float endX, unsigned seed) {
    std::mt19937 random(seed);
    Attempt out;
    State s;
    bool hold = false;
    int until = 20 + random() % 100;
    float target = 200;
    int newTarget = 0, style = 0;
    for (int step = 0; step < 40000 && s.x < endX; ++step) {
        bool want = hold;
        if (!s.ship || style == 0) {
            if (step >= until) {
                want = !hold;
                until = step + (s.ship ? 1 + random() % 60 : want ? 1 + random() % 70 : 3 + random() % 150);
            }
        }
        else if (step >= until) { // fly towards a height, including past the floor and ceiling
            want = s.flipped ? s.y + s.vy * 6 > target : s.y + s.vy * 6 < target;
            until = step + 1 + random() % 12;
        }
        if (s.ship && step >= newTarget) {
            target = 60.f + random() % 360;
            style = random() % 4;
            newTarget = step + 40 + random() % 250;
        }
        if (want != hold) out.toggles.push_back(step);
        hold = want;
        bool const ship = s.ship;
        level.step(s, hold, true);
        out.switches += ship != s.ship;
    }
    return out;
}

int main(int argc, char** argv) {
    if (argc < 6) return 2;
    Level level = loadLevel(argv[1]);
    float const endX = static_cast<float>(std::atof(argv[2]));
    unsigned const seed = std::atoi(argv[3]);
    size_t const count = std::atoi(argv[4]);
    std::vector<Attempt> attempts;
    for (unsigned i = 0; i < 400; ++i) attempts.push_back(plan(level, endX, seed + i));
    std::stable_sort(attempts.begin(), attempts.end(), [](auto const& a, auto const& b) { return a.switches > b.switches; });
    std::FILE* file = std::fopen(argv[5], "w");
    if (!file) return 1;
    for (size_t i = 0; i < count; ++i) {
        for (int step : attempts[i].toggles) std::fprintf(file, "%d ", step);
        std::fprintf(file, "\n");
    }
    std::fclose(file);
    std::printf("  mode changes per attempt:");
    for (size_t i = 0; i < count; ++i) std::printf(" %d", attempts[i].switches);
    std::printf("\n");
}
