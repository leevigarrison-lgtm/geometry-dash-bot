#include "Scan.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_set>

using namespace geode::prelude;

namespace gdbot {

char const* typeName(GameObjectType type) {
    switch (type) {
        case GameObjectType::Solid: return "solid";
        case GameObjectType::Hazard: return "hazard";
        case GameObjectType::InverseGravityPortal: return "gravity_portal_inverse";
        case GameObjectType::NormalGravityPortal: return "gravity_portal_normal";
        case GameObjectType::ShipPortal: return "ship_portal";
        case GameObjectType::CubePortal: return "cube_portal";
        case GameObjectType::Decoration: return "decoration";
        case GameObjectType::YellowJumpPad: return "yellow_pad";
        case GameObjectType::PinkJumpPad: return "pink_pad";
        case GameObjectType::GravityPad: return "gravity_pad";
        case GameObjectType::YellowJumpRing: return "yellow_orb";
        case GameObjectType::PinkJumpRing: return "pink_orb";
        case GameObjectType::GravityRing: return "gravity_orb";
        case GameObjectType::InverseMirrorPortal: return "mirror_portal_on";
        case GameObjectType::NormalMirrorPortal: return "mirror_portal_off";
        case GameObjectType::BallPortal: return "ball_portal";
        case GameObjectType::RegularSizePortal: return "size_portal_normal";
        case GameObjectType::MiniSizePortal: return "size_portal_mini";
        case GameObjectType::UfoPortal: return "ufo_portal";
        case GameObjectType::Modifier: return "modifier";
        case GameObjectType::Breakable: return "breakable";
        case GameObjectType::SecretCoin: return "secret_coin";
        case GameObjectType::DualPortal: return "dual_portal";
        case GameObjectType::SoloPortal: return "solo_portal";
        case GameObjectType::Slope: return "slope";
        case GameObjectType::WavePortal: return "wave_portal";
        case GameObjectType::RobotPortal: return "robot_portal";
        case GameObjectType::TeleportPortal: return "teleport_portal";
        case GameObjectType::GreenRing: return "green_orb";
        case GameObjectType::Collectible: return "collectible";
        case GameObjectType::UserCoin: return "user_coin";
        case GameObjectType::DropRing: return "drop_orb";
        case GameObjectType::SpiderPortal: return "spider_portal";
        case GameObjectType::RedJumpPad: return "red_pad";
        case GameObjectType::RedJumpRing: return "red_orb";
        case GameObjectType::CustomRing: return "custom_orb";
        case GameObjectType::DashRing: return "dash_orb";
        case GameObjectType::GravityDashRing: return "gravity_dash_orb";
        case GameObjectType::CollisionObject: return "collision_block";
        case GameObjectType::Special: return "special";
        case GameObjectType::SwingPortal: return "swing_portal";
        case GameObjectType::GravityTogglePortal: return "gravity_portal_toggle";
        case GameObjectType::SpiderOrb: return "spider_orb";
        case GameObjectType::SpiderPad: return "spider_pad";
        case GameObjectType::EnterEffectObject: return "enter_effect";
        case GameObjectType::TeleportOrb: return "teleport_orb";
        case GameObjectType::AnimatedHazard: return "animated_hazard";
        default: return nullptr;
    }
}

bool isHazard(GameObjectType type) {
    return type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard;
}

static std::vector<int> groupsOf(GameObject* object) {
    std::vector<int> groups;
    if (!object->m_groups) return groups;
    int count = std::clamp<int>(object->m_groupCount, 0, 10);
    for (int i = 0; i < count; ++i) groups.push_back((*object->m_groups)[i]);
    return groups;
}

// Triggers that move, rotate, scale, animate or toggle the objects in a group.
static bool changesGroup(int id) {
    static std::unordered_set<int> const ids {
        901, 1049, 1346, 1347, 1585, 1814, 2067, 3006, 3007, 3008, 3011, 3012, 3013, 3016, 3033
    };
    return ids.contains(id);
}

using ObjectKey = std::tuple<int, long, long>;

// The level text stores y without the 90-unit ground offset the game adds.
static std::map<ObjectKey, int> parseLevelData(std::string const& data, int& total) {
    std::map<ObjectKey, int> found;
    size_t start = data.find(';'); // everything before the first ';' is level settings
    while (start != std::string::npos && start + 1 < data.size()) {
        size_t end = data.find(';', start + 1);
        auto stop = end == std::string::npos ? data.size() : end;
        int id = 0;
        double x = 0, y = 0;
        size_t at = start + 1;
        while (at < stop) {
            size_t keyEnd = std::min(data.find(',', at), stop);
            size_t valueEnd = keyEnd < stop ? std::min(data.find(',', keyEnd + 1), stop) : stop;
            if (keyEnd < stop) {
                std::string_view key(data.data() + at, keyEnd - at);
                if (key == "1") id = std::atoi(data.c_str() + keyEnd + 1);
                else if (key == "2") x = std::atof(data.c_str() + keyEnd + 1);
                else if (key == "3") y = std::atof(data.c_str() + keyEnd + 1);
            }
            at = valueEnd + 1;
        }
        if (id == 104) id = 915; // the game upgrades old line color triggers on load
        if (id > 0) {
            ++total;
            ++found[{id, std::lround(x), std::lround(y + 90.0)}];
        }
        start = end;
    }
    return found;
}

LevelScan scanLevel(PlayLayer* layer, std::string const& levelData) {
    LevelScan scan;
    scan.levelId = layer->m_level->m_levelID.value();
    scan.levelName = layer->m_level->m_levelName;

    auto expected = parseLevelData(levelData, scan.source.inLevelData);
    std::unordered_set<int> changingGroups;

    for (auto object : CCArrayExt<GameObject*>(layer->m_objects)) {
        // The game adds these itself: a fake spike that catches noclip cheats, and
        // the player's own collision block. Neither is part of the level.
        if (object == layer->m_anticheatSpike || object->m_objectID == 0) continue;
        ++scan.totalObjects;

        if (!expected.empty()) {
            ObjectKey key { object->m_objectID, std::lround(object->m_startPosition.x), std::lround(object->m_startPosition.y) };
            auto it = expected.find(key);
            if (it != expected.end() && it->second > 0) {
                --it->second;
                ++scan.source.matched;
            }
            else ++scan.source.extraById[object->m_objectID];
        }

        if (object->m_isTrigger) {
            if (auto effect = typeinfo_cast<EffectGameObject*>(object)) {
                ScannedTrigger t;
                t.id = object->m_objectID;
                t.x = object->m_positionX;
                t.y = object->m_positionY;
                t.targetGroup = effect->m_targetGroupID;
                t.centerGroup = effect->m_centerGroupID;
                t.duration = effect->m_duration;
                t.touch = effect->m_isTouchTriggered;
                t.spawn = effect->m_isSpawnTriggered;
                t.multi = effect->m_isMultiTriggered;
                t.move = effect->m_moveOffset;
                t.degrees = effect->m_rotationDegrees;
                t.times360 = effect->m_times360;
                t.easing = static_cast<int>(effect->m_easingType);
                t.easingRate = effect->m_easingRate;
                t.activateGroup = effect->m_activateGroup;
                t.groups = groupsOf(object);
                if (changesGroup(t.id) && t.targetGroup > 0) changingGroups.insert(t.targetGroup);
                scan.triggers.push_back(std::move(t));
            }
            continue;
        }
        if (object->m_objectType == GameObjectType::Decoration) {
            ++scan.decorations;
            continue;
        }
        if (object->m_isNoTouch) {
            ++scan.noTouch;
            continue;
        }
        if (!typeName(object->m_objectType)) ++scan.unknownTypes[static_cast<int>(object->m_objectType)];

        ScannedObject s;
        s.source = object;
        s.id = object->m_objectID;
        s.uid = object->m_uniqueID;
        s.type = object->m_objectType;
        s.x = object->m_positionX;
        s.y = object->m_positionY;
        s.rotation = object->getObjectRotation();
        s.rect = object->getObjectRect();
        s.corners = {
            ccp(s.rect.getMinX(), s.rect.getMinY()), ccp(s.rect.getMaxX(), s.rect.getMinY()),
            ccp(s.rect.getMaxX(), s.rect.getMaxY()), ccp(s.rect.getMinX(), s.rect.getMaxY())
        };
        s.passable = object->m_isPassable;
        s.groups = groupsOf(object);
        if (s.type == GameObjectType::Slope) s.slopeDirection = object->m_slopeDirection;

        if (float radius = object->getObjectRadius(); radius > 0) {
            s.shape = Shape::Circle;
            s.radius = radius;
            s.rect = CCRect(s.x - radius, s.y - radius, radius * 2, radius * 2);
        }
        else if (object->m_shouldUseOuterOb) {
            object->updateOrientedBox();
            if (auto box = object->getOrientedBox()) {
                s.shape = Shape::OrientedBox;
                s.corners = box->m_corners;
                s.rect = box->getBoundingRect();
            }
        }
        scan.objects.push_back(std::move(s));
    }

    for (auto const& [key, count] : expected) {
        if (count > 0) scan.source.missingById[std::get<0>(key)] += count;
    }

    std::ranges::sort(scan.objects, {}, [](auto const& o) { return o.rect.getMinX(); });
    for (size_t i = 0; i < scan.objects.size(); ++i) {
        auto& o = scan.objects[i];
        scan.index[o.source] = i;
        scan.maxWidth = std::max(scan.maxWidth, o.rect.size.width);
        scan.endX = std::max(scan.endX, o.rect.getMaxX());
        o.canMove = std::ranges::any_of(o.groups, [&](int g) { return changingGroups.contains(g); });
    }
    return scan;
}

static bool overlapOnAxes(std::array<CCPoint, 4> const& a, std::array<CCPoint, 4> const& b, float tolerance) {
    for (int i = 0; i < 2; ++i) {
        CCPoint axis = (a[i + 1] - a[i]);
        float length = axis.getLength();
        if (length <= 0) continue;
        axis = axis / length;
        float minA = INFINITY, maxA = -INFINITY, minB = INFINITY, maxB = -INFINITY;
        for (int j = 0; j < 4; ++j) {
            float pa = a[j].dot(axis), pb = b[j].dot(axis);
            minA = std::min(minA, pa); maxA = std::max(maxA, pa);
            minB = std::min(minB, pb); maxB = std::max(maxB, pb);
        }
        if (minA > maxB + tolerance || minB > maxA + tolerance) return false;
    }
    return true;
}

bool touches(ScannedObject const& object, PlayerObject* player, float tolerance) {
    CCRect p = player->getObjectRect();
    if (object.shape == Shape::Circle) {
        float dx = object.x - std::clamp<float>(object.x, p.getMinX(), p.getMaxX());
        float dy = object.y - std::clamp<float>(object.y, p.getMinY(), p.getMaxY());
        float reach = object.radius + tolerance;
        return dx * dx + dy * dy <= reach * reach;
    }
    if (object.shape == Shape::OrientedBox) {
        player->updateOrientedBox();
        if (auto box = player->getOrientedBox()) {
            return overlapOnAxes(object.corners, box->m_corners, tolerance)
                && overlapOnAxes(box->m_corners, object.corners, tolerance);
        }
    }
    return object.rect.getMinX() <= p.getMaxX() + tolerance && object.rect.getMaxX() >= p.getMinX() - tolerance
        && object.rect.getMinY() <= p.getMaxY() + tolerance && object.rect.getMaxY() >= p.getMinY() - tolerance;
}

static matjson::Value countsToJson(std::unordered_map<int, int> const& counts) {
    auto json = matjson::Value::object();
    for (auto const& [id, count] : std::map<int, int>(counts.begin(), counts.end())) json[std::to_string(id)] = count;
    return json;
}

static matjson::Value groupsToJson(std::vector<int> const& groups) {
    auto json = matjson::Value::array();
    for (int g : groups) json.push(g);
    return json;
}

matjson::Value toJson(LevelScan const& scan) {
    auto json = matjson::Value::object();
    json["format"] = 1;
    json["level_id"] = scan.levelId;
    json["level_name"] = scan.levelName;
    json["total_objects"] = scan.totalObjects;
    json["decorations_skipped"] = scan.decorations;
    json["no_touch_skipped"] = scan.noTouch;
    json["unknown_types"] = countsToJson(scan.unknownTypes);

    auto source = matjson::Value::object();
    source["objects_in_level_data"] = scan.source.inLevelData;
    source["matched"] = scan.source.matched;
    source["missing_by_id"] = countsToJson(scan.source.missingById);
    source["extra_by_id"] = countsToJson(scan.source.extraById);
    json["level_data_check"] = source;

    auto objects = matjson::Value::array();
    for (auto const& o : scan.objects) {
        auto j = matjson::Value::object();
        j["id"] = o.id;
        j["uid"] = o.uid;
        auto name = typeName(o.type);
        j["type"] = name ? std::string(name) : fmt::format("unknown_{}", static_cast<int>(o.type));
        j["x"] = o.x;
        j["y"] = o.y;
        if (o.rotation != 0) j["rotation"] = o.rotation;
        if (o.shape == Shape::Circle) j["radius"] = o.radius;
        else if (o.shape == Shape::OrientedBox) {
            auto corners = matjson::Value::array();
            for (auto const& c : o.corners) {
                auto point = matjson::Value::array();
                point.push(c.x);
                point.push(c.y);
                corners.push(point);
            }
            j["corners"] = corners;
        }
        else {
            auto box = matjson::Value::array();
            box.push(o.rect.getMinX());
            box.push(o.rect.getMinY());
            box.push(o.rect.size.width);
            box.push(o.rect.size.height);
            j["box"] = box;
        }
        if (o.slopeDirection >= 0) j["slope_direction"] = o.slopeDirection;
        if (o.passable) j["passable"] = true;
        if (o.canMove) j["can_change"] = true;
        if (!o.groups.empty()) j["groups"] = groupsToJson(o.groups);
        objects.push(j);
    }
    json["objects"] = objects;

    auto triggers = matjson::Value::array();
    for (auto const& t : scan.triggers) {
        auto j = matjson::Value::object();
        j["id"] = t.id;
        j["x"] = t.x;
        j["y"] = t.y;
        j["target_group"] = t.targetGroup;
        j["center_group"] = t.centerGroup;
        j["duration"] = t.duration;
        j["touch"] = t.touch;
        j["spawn"] = t.spawn;
        j["multi"] = t.multi;
        j["move_x"] = t.move.x;
        j["move_y"] = t.move.y;
        j["degrees"] = t.degrees;
        j["times_360"] = t.times360;
        j["easing"] = t.easing;
        j["easing_rate"] = t.easingRate;
        j["activate_group"] = t.activateGroup;
        if (!t.groups.empty()) j["groups"] = groupsToJson(t.groups);
        triggers.push(j);
    }
    json["triggers"] = triggers;
    return json;
}

}
