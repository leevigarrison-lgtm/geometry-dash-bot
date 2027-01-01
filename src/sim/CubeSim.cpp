#include "CubeSim.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>

namespace gdbot::sim {

namespace {

constexpr float kStepX = 5.77000189f * 0.9f * 0.25f;
constexpr double kStepY = 0.9 * 0.25;
constexpr double kGravity = 0.958199 * 0.9 * 0.25;
constexpr double kJump = 11.18;
constexpr double kMaxFall = 15;
constexpr double kYellowPad = 16;
constexpr double kPinkPad = 10.4;
constexpr double kGravityPad = 6.4;
constexpr float kMaxY = 2790;
constexpr float kHalf = 15;       // full hitbox
constexpr float kInnerHalf = 4.5f; // only this part dies inside a block
constexpr float kLandDepth = 10;  // how deep into a block the player can be and still land on it
constexpr float kShipLandDepth = 6;
constexpr float kFloorY = 105;
constexpr float kShipHeight = 300; // distance between floor and ceiling in ship sections
constexpr double kShipMaxRise = 8;
constexpr double kShipMaxFall = 6.4;
constexpr float kSectionWidth = 100;
constexpr double kFallingSpeed = 2 * 0.958199; // the game counts anything slower upwards as falling
constexpr float kMaxSnap = 1;

double round3(double value) { return std::round(value * 1000) / 1000; }

bool overlaps(Object const& o, float x, float y, float half) {
    return o.left <= x + half && o.right >= x - half && o.bottom <= y + half && o.top >= y - half;
}

bool touchesHazard(Object const& o, float x, float y) {
    if (o.radius <= 0) return overlaps(o, x, y, kHalf);
    float dx = o.x - std::clamp(o.x, x - kHalf, x + kHalf);
    float dy = o.y - std::clamp(o.y, y - kHalf, y + kHalf);
    return dx * dx + dy * dy <= o.radius * o.radius;
}

}

static bool used(State const& s, int orb) {
    return std::find(s.usedOrbs.begin(), s.usedOrbs.end(), orb) != s.usedOrbs.end();
}

static void use(State& s, int orb) {
    s.usedOrbs = {orb, s.usedOrbs[0], s.usedOrbs[1]};
}

static int sectionOf(float x) { return std::max(0, static_cast<int>(x / kSectionWidth)); }

Level::Level(std::vector<Object> objects) : m_objects(std::move(objects)) {
    std::sort(m_objects.begin(), m_objects.end(), [](auto const& a, auto const& b) {
        int const sa = sectionOf(a.x), sb = sectionOf(b.x);
        return sa != sb ? sa < sb : a.order < b.order;
    });
    float extent = 0;
    for (size_t i = 0; i < m_objects.size(); ++i) {
        auto const& o = m_objects[i];
        while (static_cast<int>(m_sectionStart.size()) <= sectionOf(o.x)) m_sectionStart.push_back(static_cast<int>(i));
        extent = std::max({extent, o.x - o.left, o.right - o.x});
    }
    m_sectionStart.push_back(static_cast<int>(m_objects.size()));
    m_reach = static_cast<int>((extent + kHalf) / kSectionWidth) + 1;
}

std::pair<int, int> Level::nearby(float x) const {
    int const sections = static_cast<int>(m_sectionStart.size()) - 1;
    int const section = sectionOf(x);
    int const first = std::min(std::max(section - m_reach, 0), sections);
    int const last = std::min(section + m_reach + 1, sections);
    return {m_sectionStart[first], m_sectionStart[std::max(first, last)]};
}

void Level::step(State& s, bool hold, bool ignoreDeath) const {
    if ((s.dead && !ignoreDeath) || s.left) return;
    s.dead = false;
    s.killer = 0;
    double up = s.flipped ? -1 : 1;

    bool const pressed = hold && !s.holding;
    s.holding = hold;
    if (pressed) s.pressUnused = true;
    if (!hold) s.pressUnused = false;

    // A press uses an orb the player is already touching, even in the air. The game
    // forgets an orb one step late, so one that was just left still counts. Jumping off
    // the ground while touching an orb uses it up too, without an extra boost.
    bool orbJump = false;
    if (pressed) {
        auto const [begin, end] = nearby(s.x);
        for (int index = end - 1; index >= begin; --index) {
            auto const& o = m_objects[index];
            if (o.kind != Kind::YellowOrb || used(s, index)) continue;
            if (!overlaps(o, s.x, s.y, kHalf) && !overlaps(o, s.previousX, s.previousY, kHalf)) continue;
            use(s, index);
            orbJump = true;
            break;
        }
    }

    // A fresh press jumps before gravity applies; a held jump replaces gravity for one step.
    if (orbJump || (!s.ship && s.grounded && hold)) {
        s.vy = up * kJump;
        if (pressed) s.vy = round3(s.vy - up * kGravity);
        s.grounded = false;
        s.pressUnused = false;
    }
    else if (s.ship) {
        s.pressUnused = false; // flying uses up the press, so only a fresh one works on orbs
        bool const falling = s.flipped ? s.vy > kFallingSpeed : s.vy < kFallingSpeed;
        double const force = hold ? (falling ? 0.5 : 0.4) : (falling ? -0.32 : -0.48);
        s.vy = round3(s.vy + up * kGravity * force);
    }
    else {
        // The game's "falling" test is not symmetric, so with flipped gravity the player
        // still counts as grounded for a few steps after leaving a ceiling.
        if (s.flipped ? s.vy > kFallingSpeed : s.vy < kFallingSpeed) s.grounded = false;
        s.vy = round3(s.vy - up * kGravity);
    }
    if (s.ship) s.vy = up * std::clamp(s.vy * up, -kShipMaxFall, kShipMaxRise);
    else if (s.vy * up < -kMaxFall) s.vy = -up * kMaxFall;

    float const previousY = s.y;
    s.previousX = s.x;
    s.previousY = s.y;
    s.x += kStepX;
    s.y = static_cast<float>(s.y + s.vy * kStepY);

    // The floor only holds the player up with normal gravity. With flipped gravity the
    // player passes through it and dies.
    if (s.ship) {
        float const low = s.floor + kHalf, high = s.ceiling - kHalf;
        if (s.y < low || s.y > high) {
            s.y = std::clamp(s.y, low, high);
            s.vy = 0;
            s.grounded = true;
        }
    }
    else if (s.y < kFloorY && !s.flipped) {
        s.y = kFloorY;
        s.vy = 0;
        s.grounded = true;
    }

    auto kill = [&](int id) {
        s.dead = true;
        if (!s.killer) s.killer = id;
    };

    if (previousY > kMaxY || (s.flipped && previousY < kFloorY)) kill(0);

    auto const [begin, end] = nearby(s.x);

    // The game handles pads and portals first, then blocks, then hazards, each from right
    // to left and newest first. The order matters: landing can lift the player clear of a
    // spike within the same step, and the last block touched decides the next snap.
    for (int index = end - 1; index >= begin; --index) {
        auto const& o = m_objects[index];
        if (o.kind == Kind::Solid || o.kind == Kind::Hazard || !overlaps(o, s.x, s.y, kHalf)) continue;
        switch (o.kind) {
            case Kind::YellowPad:
            case Kind::PinkPad:
            case Kind::GravityPad:
                if (s.lastPad == index) break;
                s.lastPad = index;
                s.vy = up * (o.kind == Kind::YellowPad ? kYellowPad : o.kind == Kind::PinkPad ? kPinkPad : kGravityPad);
                s.grounded = false;
                if (o.kind == Kind::GravityPad) s.flipped = !s.flipped;
                break;
            case Kind::YellowOrb:
                if (!s.pressUnused || used(s, index)) break;
                use(s, index);
                s.pressUnused = false;
                s.vy = up * kJump;
                s.grounded = false;
                break;
            case Kind::GravityNormal:
            case Kind::GravityInverse: {
                bool const flip = o.kind == Kind::GravityInverse;
                if (s.flipped == flip) break;
                s.flipped = flip;
                s.vy /= 2;
                s.grounded = false;
                break;
            }
            case Kind::ShipPortal:
                if (s.ship) break;
                s.ship = true;
                s.floor = std::max(kFloorY - kHalf, std::floor((o.y - kShipHeight / 2) / 30) * 30);
                s.ceiling = s.floor + kShipHeight;
                s.vy /= 2;
                s.grounded = false;
                break;
            case Kind::CubePortal:
                if (!s.ship) break;
                s.ship = false;
                s.vy /= 2;
                s.grounded = false;
                break;
            case Kind::Exit: s.left = true; break;
            default: s.unsupported = true; break;
        }
        up = s.flipped ? -1 : 1;
    }

    for (int index = end - 1; index >= begin; --index) {
        auto const& o = m_objects[index];
        if (o.kind != Kind::Solid || !overlaps(o, s.x, s.y, kHalf)) continue;
        bool const falling = s.vy * up <= 0;
        // A ship can also slide along the underside of a block.
        bool const under = s.ship ? s.vy > 0 || (s.vy == 0 && s.flipped) : s.flipped;
        float const depth = under
            ? std::min(s.y, previousY) + kHalf - o.bottom
            : o.top - (std::max(s.y, previousY) - kHalf);
        if ((!falling && !s.ship) || depth > (s.ship ? kShipLandDepth : kLandDepth)) {
            if (overlaps(o, s.x, s.y, kInnerHalf)) kill(o.id);
            continue;
        }
        s.y = under ? o.bottom - kHalf : o.top + kHalf;
        s.vy = 0;
        if (under == s.flipped) s.grounded = true;
        if (!s.ship && s.lastBlock >= 0 && s.lastBlock != index) {
            auto const& from = m_objects[s.lastBlock];
            float const dx = o.x - from.x, dy = (o.y - from.y) * (s.flipped ? -1 : 1);
            auto jumped = [&](float x, float y) { return std::abs(dx - x) <= 1 && std::abs(dy - y) <= 1; };
            if (jumped(120, 30) || jumped(150, -30) || jumped(90, 60)) {
                s.x += std::clamp(o.x + s.blockOffset - s.x, -kMaxSnap, kMaxSnap);
            }
        }
        s.lastBlock = index;
        s.blockOffset = s.x - o.x;
    }

    for (int index = end - 1; index >= begin; --index) {
        auto const& o = m_objects[index];
        if (o.kind == Kind::Hazard && touchesHazard(o, s.x, s.y)) kill(o.id);
    }
}

Level loadLevel(std::string const& path) {
    std::ifstream file(path);
    std::vector<Object> objects;
    int kind = 0;
    Object o;
    while (file >> kind >> o.id >> o.x >> o.y >> o.left >> o.bottom >> o.right >> o.top >> o.radius >> o.order) {
        o.kind = static_cast<Kind>(kind);
        objects.push_back(o);
    }
    return Level(std::move(objects));
}

}
