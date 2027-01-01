#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Cube physics at normal size and normal speed, reproduced from recordings of the
// real game. Has no game dependencies, so it can run many paths at once.
namespace gdbot::sim {

enum class Kind : uint8_t { Solid, Hazard, YellowPad, GravityPad, GravityNormal, GravityInverse, Exit, Unsupported, YellowOrb, ShipPortal, CubePortal, PinkPad };

struct Object {
    Kind kind = Kind::Solid;
    float left = 0, bottom = 0, right = 0, top = 0;
    float x = 0, y = 0;   // object position, used for the snap between blocks
    float radius = 0;     // above zero for round hazards
    int id = 0;
    int order = 0;        // creation order, which decides collision order within a section
};

struct State {
    float x = 0, y = 105;
    double vy = 0;
    bool grounded = true;
    bool flipped = false;
    bool ship = false;
    float floor = 90;         // the ship flies between these
    float ceiling = 390;
    bool holding = false;
    bool pressUnused = false; // the current press has not caused a jump yet, so an orb can use it
    bool dead = false;
    bool left = false;       // reached a portal to a mode this simulator does not cover
    bool unsupported = false; // touched an object this simulator does not cover
    int killer = 0;          // ID of the object that killed the player, 0 when out of bounds
    int lastBlock = -1;      // index of the block last landed on
    float blockOffset = 0;   // player x minus that block's x when landing
    int lastPad = -1;        // pads and orbs only trigger once
    std::array<int, 3> usedOrbs = {-1, -1, -1}; // newest first
    float previousX = 0, previousY = 105; // position one step earlier
};

class Level {
public:
    explicit Level(std::vector<Object> objects);
    std::vector<Object> const& objects() const { return m_objects; }

    // Advances one physics step (1/240 s). With ignoreDeath the run continues and
    // dead only reports whether this step would have killed the player.
    void step(State& state, bool hold, bool ignoreDeath = false) const;

private:
    std::pair<int, int> nearby(float x) const; // range of objects close enough to touch

    std::vector<Object> m_objects;   // sorted by section, then creation order
    std::vector<int> m_sectionStart; // index of the first object of each section
    int m_reach = 1;                 // sections to check on each side of the player
};

// Reads the text format written by tests/compare.py.
Level loadLevel(std::string const& path);

}
