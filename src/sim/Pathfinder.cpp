#include "Pathfinder.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>

namespace gdbot::sim {

namespace {

constexpr int kTapSteps = 12;    // preferred press length, 50 ms
constexpr int kMaxShift = 40;    // furthest a press is moved when centring it
constexpr int kMaxReplay = 2400; // steps to replay after a change before giving up on it
constexpr size_t kNodeLimit = 4'000'000;
constexpr int kPressCost = 80;   // in held steps: below this, holding beats pressing again

struct Path {
    State state;
    int node = -1; // last change of the button
    bool changed = false; // the button changed on this step and has no node yet
    int cost = 0; // lower is simpler to play: few presses and no long holds
};

struct Node {
    int parent, step;
    bool hold;
};

bool usable(State const& s) { return !s.dead && !s.unsupported; }
bool finished(State const& s, SearchOptions const& o) { return s.left || (o.endX > 0 && s.x >= o.endX); }

// Paths with the same key are treated as the same position. The one kept is always a
// real simulated path, so merging never makes a route inaccurate.
uint64_t keyOf(State const& s, float baseX) {
    // A ship has far more possible positions than a cube, so it gets a coarser grid.
    auto const y = static_cast<uint64_t>(std::lround(s.y * (s.ship ? 1 : 10))) & 0xFFFF;
    auto const vy = static_cast<uint64_t>(std::lround(s.vy * (s.ship ? 5 : 100)) + 4096) & 0x1FFF;
    auto const x = static_cast<uint64_t>(std::lround((s.x - baseX) * 4) + 512) & 0x3FF;
    auto const orb = static_cast<uint64_t>(s.usedOrbs[0] + 1) & 0xFFFFF;
    return y | vy << 16 | x << 29 | orb << 39 | uint64_t(s.grounded) << 59 | uint64_t(s.flipped) << 60
        | uint64_t(s.holding) << 61 | uint64_t(s.pressUnused) << 62 | uint64_t(s.ship) << 63;
}

// Drops paths beyond the limit while keeping a spread of heights and situations.
void thin(std::vector<Path>& paths, size_t limit) {
    std::stable_sort(paths.begin(), paths.end(), [](auto const& a, auto const& b) { return a.cost < b.cost; });
    std::map<std::tuple<int, int, bool, bool>, int> seen;
    std::vector<std::pair<int, size_t>> order;
    for (size_t i = 0; i < paths.size(); ++i) {
        auto const& s = paths[i].state;
        order.emplace_back(seen[{static_cast<int>(s.y / 15), s.ship ? static_cast<int>(std::floor(s.vy / 2)) : 0, s.grounded, s.flipped}]++, i);
    }
    std::sort(order.begin(), order.end());
    std::vector<Path> kept;
    kept.reserve(limit);
    for (size_t i = 0; i < limit; ++i) kept.push_back(paths[order[i].second]);
    paths = std::move(kept);
}

// Forgets button changes that no remaining path uses.
void compact(std::vector<Node>& nodes, std::vector<Path>& paths) {
    std::vector<int> index(nodes.size(), -1);
    for (auto const& p : paths) {
        for (int n = p.node; n >= 0 && index[n] < 0; n = nodes[n].parent) index[n] = 0;
    }
    int count = 0;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (index[i] < 0) continue;
        Node node = nodes[i];
        if (node.parent >= 0) node.parent = index[node.parent]; // parents always come first
        index[i] = count;
        nodes[count++] = node;
    }
    nodes.resize(count);
    for (auto& p : paths) if (p.node >= 0) p.node = index[p.node];
}

Route search(Level const& level, SearchOptions const& options, size_t limit) {
    Route route;
    std::vector<Node> nodes;
    std::vector<Path> paths(1), next;
    std::unordered_map<uint64_t, size_t> seen;

    for (int step = 0; step < options.maxSteps && !paths.empty(); ++step) {
        if (options.cancel && *options.cancel) break;
        next.clear();
        seen.clear();
        Path const* best = nullptr;
        Path done;
        float const baseX = paths.front().state.x;
        for (auto const& path : paths) {
            for (bool hold : {false, true}) {
                Path p = path;
                level.step(p.state, hold);
                ++route.simulated;
                if (!usable(p.state)) continue;
                route.furthestX = std::max(route.furthestX, p.state.x);
                p.cost += hold;
                p.changed = hold != path.state.holding;
                if (p.changed && hold) p.cost += kPressCost;
                if (finished(p.state, options)) {
                    if (!best || p.cost < best->cost) { done = p; best = &done; }
                    continue;
                }
                auto [it, fresh] = seen.try_emplace(keyOf(p.state, baseX), next.size());
                if (fresh) next.push_back(p);
                else if (p.cost < next[it->second].cost) next[it->second] = p;
            }
        }
        auto record = [&](Path& p) {
            if (!p.changed) return;
            nodes.push_back({p.node, step, p.state.holding});
            p.node = static_cast<int>(nodes.size()) - 1;
        };
        if (best) {
            record(done);
            route.found = true;
            route.steps = step + 1;
            int release = route.steps;
            for (int n = best->node; n >= 0; n = nodes[n].parent) {
                if (nodes[n].hold) route.presses.push_back({nodes[n].step, release, 0});
                else release = nodes[n].step;
            }
            std::reverse(route.presses.begin(), route.presses.end());
            return route;
        }
        if (next.size() > limit) {
            route.exhaustive = false;
            thin(next, limit);
        }
        for (auto& p : next) record(p);
        std::swap(paths, next);
        if (nodes.size() > kNodeLimit) compact(nodes, paths);
    }
    if (!paths.empty()) route.exhaustive = false;
    return route;
}

bool sameFuture(State const& a, State const& b) {
    return a.x == b.x && a.y == b.y && a.vy == b.vy && a.ship == b.ship && a.grounded == b.grounded && a.flipped == b.flipped
        && a.holding == b.holding && a.pressUnused == b.pressUnused && a.lastBlock == b.lastBlock
        && a.blockOffset == b.blockOffset && a.lastPad == b.lastPad && a.usedOrbs == b.usedOrbs
        && a.previousX == b.previousX && a.previousY == b.previousY;
}

// Does the route still work with press i changed? Only replays the part that can differ
// from the known good run, and gives up when the two runs stay different for long.
bool stillWorks(Level const& level, std::vector<Press> const& trial, size_t i, std::vector<Press> const& current,
    std::vector<State> const& known, SearchOptions const& options) {
    int step = std::min(trial[i].start, current[i].start);
    int const changedUntil = std::max(trial[i].end, current[i].end);
    State s = step > 0 ? known[step - 1] : State {};
    for (size_t next = i; step < options.maxSteps; ++step) {
        while (next < trial.size() && step >= trial[next].end) ++next;
        level.step(s, next < trial.size() && step >= trial[next].start);
        if (!usable(s)) return false;
        if (finished(s, options)) return true;
        if (step > changedUntil + kMaxReplay) return false;
        if (step > changedUntil && step < static_cast<int>(known.size()) && sameFuture(s, known[step])) return true;
    }
    return false;
}

// Gives each press a normal length and moves it to the middle of the steps that work.
// Presses in a ship section stay as they are: changing one moves the rest of the flight.
void relax(Level const& level, Route& route, SearchOptions const& options) {
    auto& presses = route.presses;
    auto known = playRoute(level, presses, options);
    auto inShip = [&](size_t i) { return known[presses[i].start].ship; };
    for (size_t i = 0; i < presses.size(); ++i) {
        if (inShip(i)) continue;
        int const limit = i + 1 < presses.size() ? presses[i + 1].start - 1 : presses[i].start + kTapSteps;
        auto trial = presses;
        trial[i].end = std::max(trial[i].start + 1, std::min(trial[i].start + kTapSteps, limit));
        if (!stillWorks(level, trial, i, presses, known, options)) continue;
        presses = trial;
        known = playRoute(level, presses, options);
    }
    auto reach = [&](size_t i, int direction) {
        auto trial = presses;
        int shift = 0;
        while (shift < kMaxShift) {
            trial[i].start += direction;
            trial[i].end += direction;
            if (trial[i].start < 0 || (i > 0 && trial[i].start <= trial[i - 1].end)) break;
            if (i + 1 < trial.size() && trial[i].end >= trial[i + 1].start) break;
            if (!stillWorks(level, trial, i, presses, known, options)) break;
            ++shift;
        }
        return shift;
    };
    for (int pass = 0; pass < 3; ++pass) {
        for (size_t i = 0; i < presses.size(); ++i) {
            if (inShip(i)) continue;
            int const move = (reach(i, 1) - reach(i, -1)) / 2;
            presses[i].start += move;
            presses[i].end += move;
            if (move) known = playRoute(level, presses, options);
        }
    }
    for (size_t i = 0; i < presses.size(); ++i) presses[i].windowSize = inShip(i) ? 0 : reach(i, 1) + reach(i, -1) + 1;
    route.steps = static_cast<int>(known.size());
    route.found = usable(known.back()) && finished(known.back(), options);
}

}

std::vector<State> playRoute(Level const& level, std::vector<Press> const& presses, SearchOptions const& options) {
    std::vector<State> states;
    State s;
    size_t next = 0;
    for (int step = 0; step < options.maxSteps; ++step) {
        while (next < presses.size() && step >= presses[next].end) ++next;
        level.step(s, next < presses.size() && step >= presses[next].start);
        states.push_back(s);
        if (!usable(s) || finished(s, options)) break;
    }
    return states;
}

Route findRoute(Level const& level, SearchOptions const& options) {
    Route route;
    long long simulated = 0;
    // Start small and widen only when every kept path died.
    for (size_t limit = options.maxPaths, tries = 0; tries < 4; limit *= 4, ++tries) {
        route = search(level, options, limit);
        simulated += route.simulated;
        if (route.found || route.exhaustive || (options.cancel && *options.cancel)) break;
    }
    route.simulated = simulated;
    if (route.found) relax(level, route, options);
    return route;
}

}
