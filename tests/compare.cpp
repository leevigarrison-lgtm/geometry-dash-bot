// Plays the recorded inputs through the simulator and compares every step with the game.
#include "../src/sim/CubeSim.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>

using namespace gdbot::sim;

struct Row {
    int attempt, step, hold;
    float x, y;
    double vy;
    int ground, flipped, mode, died;
};

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    Level level = loadLevel(argv[1]);
    std::ifstream file(argv[2]);

    Row row {}, last {};
    State s;
    bool have = false, wasOutside = false;
    long shipSteps = 0;
    long steps = 0, motionWrong = 0, deathsReal = 0, deathsMatched = 0, deathsFalse = 0, run = 0, longest = 0, skipped = 0;
    int shown = 0;
    double worst = 0;

    while (file >> row.attempt >> row.step >> row.hold >> row.x >> row.y >> row.vy >> row.ground >> row.flipped >> row.mode >> row.died) {
        bool const resync = !have || row.attempt != last.attempt || last.mode > 1;
        if (row.mode > 1) { last = row; have = true; continue; }
        auto sync = [&](Row const& r) {
            s.x = r.x; s.y = r.y; s.vy = r.vy;
            s.grounded = r.ground; s.flipped = r.flipped; s.ship = r.mode == 1; s.holding = r.hold;
            s.left = s.unsupported = false;
        };
        if (resync) {
            s = {};
            sync(row);
            run = 0;
            last = row; have = true;
            continue;
        }
        State const before = s;
        level.step(s, row.hold, true);
        if (s.left || s.unsupported) { // outside what the simulator covers: continue from the game's state
            ++skipped;
            sync(row);
            last = row;
            continue;
        }
        ++steps;
        shipSteps += row.mode == 1;
        // Whether a ship counts as grounded has no effect on how it flies, so it is not compared.
        double const error = std::max<double>(std::abs(s.x - row.x), std::abs(s.y - row.y));
        bool const motionOk = error < 0.01 && std::abs(s.vy - row.vy) < 0.0005 && (s.ship || s.grounded == bool(row.ground)) && s.flipped == bool(row.flipped) && s.ship == (row.mode == 1);
        // Out of bounds the game only reports a death every other step. Only the
        // first one matters, because a normal run ends there.
        bool const outside = before.y > 2790 || before.y < 105;
        if (!outside) wasOutside = false;
        bool const repeat = outside && wasOutside;
        wasOutside = outside;
        bool const died = row.died >= 0;
        if (repeat) s.dead = died;
        deathsReal += died;
        deathsMatched += died && s.dead;
        deathsFalse += !died && s.dead;
        if (motionOk) {
            worst = std::max(worst, error);
            longest = std::max(longest, ++run);
        }
        else { ++motionWrong; run = 0; }
        if ((!motionOk || died != s.dead) && shown++ < 25) {
            std::printf("  attempt %d step %d: mode %d from (%.3f, %.3f, vy %.3f) game (%.3f, %.3f, vy %.3f, ground %d, flip %d, died %d) sim (%.3f, %.3f, vy %.3f, ground %d, flip %d, died %d)\n",
                row.attempt, row.step, row.mode, before.x, before.y, before.vy, row.x, row.y, row.vy, row.ground, row.flipped, row.died,
                s.x, s.y, s.vy, s.grounded, s.flipped, s.dead ? s.killer : -1);
        }
        if (!motionOk) sync(row);
        last = row;
    }
    std::printf("  steps %ld (%ld as ship) | motion mismatches %ld | longest exact run %ld | largest position error %.5f\n", steps, shipSteps, motionWrong, longest, worst);
    std::printf("  death steps %ld | predicted %ld | false deaths %ld | steps outside scope %ld\n", deathsReal, deathsMatched, deathsFalse, skipped);
    return motionWrong || deathsMatched != deathsReal || deathsFalse;
}
