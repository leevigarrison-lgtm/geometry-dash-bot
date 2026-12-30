#pragma once
#include <Geode/Geode.hpp>
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace gdbot {

enum class Shape { Box, OrientedBox, Circle };

struct ScannedObject {
    GameObject* source = nullptr; // only valid while its PlayLayer is alive
    int id = 0;
    int uid = 0;
    GameObjectType type = GameObjectType::Decoration;
    Shape shape = Shape::Box;
    double x = 0, y = 0;
    float rotation = 0;
    cocos2d::CCRect rect;                    // axis-aligned bounds
    std::array<cocos2d::CCPoint, 4> corners; // equals rect for Shape::Box
    float radius = 0;
    int slopeDirection = -1; // raw game value, -1 when not a slope
    bool passable = false;
    bool canMove = false; // in a group targeted by a motion trigger
    std::vector<int> groups;
};

struct ScannedTrigger {
    int id = 0;
    double x = 0, y = 0;
    int targetGroup = 0, centerGroup = 0;
    float duration = 0;
    bool touch = false, spawn = false, multi = false;
    cocos2d::CCPoint move;
    float degrees = 0;
    int times360 = 0;
    int easing = 0;
    float easingRate = 0;
    bool activateGroup = false;
    std::vector<int> groups;
};

// Result of comparing the scan with the level's own text data.
struct SourceCheck {
    int inLevelData = 0;
    int matched = 0;
    std::unordered_map<int, int> missingById; // in the level data, not loaded
    std::unordered_map<int, int> extraById;   // loaded, not in the level data
};

struct LevelScan {
    int levelId = 0;
    std::string levelName;
    int totalObjects = 0, decorations = 0, noTouch = 0;
    std::vector<ScannedObject> objects; // sorted by left edge
    std::vector<ScannedTrigger> triggers;
    std::unordered_map<GameObject*, size_t> index;
    std::unordered_map<int, int> unknownTypes; // game type value -> count
    SourceCheck source;
    float maxWidth = 0;
    float endX = 0;
};

char const* typeName(GameObjectType type); // nullptr when unknown
bool isHazard(GameObjectType type);

LevelScan scanLevel(PlayLayer* layer, std::string const& levelData);
matjson::Value toJson(LevelScan const& scan);

// Does the player's current hitbox touch this scanned hitbox?
bool touches(ScannedObject const& object, PlayerObject* player, float tolerance);

}
