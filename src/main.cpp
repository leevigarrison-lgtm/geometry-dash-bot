#include "AutoRun.hpp"
#include "Play.hpp"
#include "Scan.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <set>

using namespace geode::prelude;
using namespace gdbot;

namespace {

// Counts how well the scan explains the hazards the game itself reports.
struct Verification {
    int reported = 0;    // hazard touches reported by the game
    int explained = 0;   // ...where the scanned hitbox also touches the player
    int notInScan = 0;   // ...on an object the scan does not contain
    int displaced = 0;   // ...on an object a trigger may have moved
    int predicted = 0;   // physics steps where the scan says a static hazard is touched
    int unconfirmed = 0; // ...but the game reported no hazard at all
    int steps = 0;
    std::set<int> hazardsTouched;
    std::unordered_map<int, int> mismatchById;
    std::unordered_map<int, int> unconfirmedById;
};

struct Session {
    GJBaseGameLayer* layer = nullptr; // the level this scan belongs to
    std::string levelData;
    LevelScan scan;
    Verification check;
    CCDrawNode* overlay = nullptr;
    bool active = false;
    bool verifying = false;
    bool finished = false;
    bool hazardThisStep = false;
    float time = 0;
    bool holding = false;
    int shots = 0;
};

Session s_session;
std::vector<int> s_autoLevels; // developer option: levels to open one after another
bool s_autoRun = false;
bool s_autoRecord = false;
bool s_autoPlay = false;
int s_autoSkip = -1;
int s_autoRuns = 3;
bool s_autoLag = false;
int s_autoSeed = 1000; // recordings with the same seed press at the same steps
float s_autoSpeed = 1; // game speed during automatic runs; physics steps stay the same length

constexpr float kTolerance = 0.05f;

bool verifyEnabled() {
    return (s_autoRun && !s_autoRecord && !s_autoPlay) || Mod::get()->getSettingValue<bool>("verify");
}

std::string fileStem(LevelScan const& scan) {
    std::string name;
    for (char c : scan.levelName) name += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
    return fmt::format("{}-{}", scan.levelId, name);
}

void saveJson(std::string const& folder, std::string const& name, matjson::Value const& json) {
    auto dir = Mod::get()->getSaveDir() / folder;
    if (auto made = file::createDirectoryAll(dir); !made) return log::error("Could not create the {} folder", folder);
    if (auto wrote = file::writeString(dir / (name + ".json"), json.dump()); !wrote) log::error("Could not save {}", name);
    else log::info("Saved {}/{}.json", folder, name);
}

ccColor4F colorFor(ScannedObject const& o) {
    if (!typeName(o.type)) return {1, 0, 1, 1};
    if (isHazard(o.type)) return {1, 0.15f, 0.15f, 1};
    if (o.type == GameObjectType::Solid || o.type == GameObjectType::Slope) return {0.2f, 0.5f, 1, 1};
    return {0.2f, 1, 0.3f, 1};
}

void drawOverlay(PlayLayer* layer) {
    auto& s = s_session;
    s.overlay->clear();
    float centre = layer->m_player1->getPositionX();
    float left = centre - 500, right = centre + 700;
    auto first = std::ranges::lower_bound(s.scan.objects, left - s.scan.maxWidth, {}, [](auto const& o) { return o.rect.getMinX(); });
    for (auto it = first; it != s.scan.objects.end() && it->rect.getMinX() < right; ++it) {
        auto line = colorFor(*it);
        ccColor4F fill = {line.r, line.g, line.b, 0.2f};
        if (it->shape == Shape::Circle) s.overlay->drawCircle(ccp(it->x, it->y), it->radius, fill, 0.6f, line, 32);
        else {
            auto corners = it->corners;
            s.overlay->drawPolygon(corners.data(), 4, fill, 0.6f, line);
        }
    }
}

}

bool gdbot::autoRecording() { return s_autoRun && s_autoRecord; }
bool gdbot::autoPlaying() { return s_autoRun && s_autoPlay; }
bool gdbot::autoLag() { return s_autoLag; }
int gdbot::autoRuns() { return s_autoRuns; }
int gdbot::autoSkip() { return s_autoSkip; }
float gdbot::autoSpeed() { return s_autoSpeed; }
int gdbot::autoSeed() { return s_autoSeed; }

void gdbot::openNextLevel() {
    if (s_autoLevels.empty()) {
        log::info("Auto run finished");
        return CCDirector::get()->end();
    }
    int id = s_autoLevels.front();
    s_autoLevels.erase(s_autoLevels.begin());
    FMODAudioEngine::sharedEngine()->setBackgroundMusicVolume(0);
    auto level = GameLevelManager::get()->getMainLevel(id, false);
    CCDirector::get()->replaceScene(PlayLayer::scene(level, false));
}

namespace {

void finishVerification() {
    auto& s = s_session;
    if (s.finished) return;
    s.finished = true;
    auto const& c = s.check;

    auto counts = [](std::unordered_map<int, int> const& map) {
        auto json = matjson::Value::object();
        for (auto const& [id, n] : map) json[std::to_string(id)] = n;
        return json;
    };
    auto json = matjson::Value::object();
    json["level_id"] = s.scan.levelId;
    json["level_name"] = s.scan.levelName;
    json["reached_x"] = PlayLayer::get()->m_player1->getPositionX();
    json["last_hitbox_x"] = s.scan.endX;
    json["physics_steps"] = c.steps;
    json["hazard_touches_reported"] = c.reported;
    json["explained_by_scan"] = c.explained;
    json["not_in_scan"] = c.notInScan;
    json["possibly_moved_by_trigger"] = c.displaced;
    json["distinct_hazards_touched"] = static_cast<int>(c.hazardsTouched.size());
    json["steps_scan_predicted_touch"] = c.predicted;
    json["steps_game_did_not_confirm"] = c.unconfirmed;
    json["mismatch_by_id"] = counts(c.mismatchById);
    json["unconfirmed_by_id"] = counts(c.unconfirmedById);
    saveJson("verify", fileStem(s.scan), json);

    if (s_autoRun) Loader::get()->queueInMainThread([] { openNextLevel(); });
}

// Renders the current frame, so the overlay can be checked without a screen capture.
void saveShot() {
    auto size = CCDirector::get()->getWinSize();
    auto target = CCRenderTexture::create(size.width, size.height);
    target->begin();
    CCDirector::get()->getRunningScene()->visit();
    target->end();
    auto dir = Mod::get()->getSaveDir() / "shots";
    if (!file::createDirectoryAll(dir)) return;
    auto path = dir / fmt::format("{}-{}.png", fileStem(s_session.scan), s_session.shots++);
    target->saveToFile(path.string().c_str());
}

}

class $modify(BotPlayLayer, PlayLayer) {
    void prepareCreateObjectsFromSetup(std::string& levelString) {
        s_session = {};
        s_session.layer = this;
        s_session.levelData = levelString.starts_with("H4s")
            ? std::string(ZipUtils::decompressString(levelString, false, 0)) : std::string(levelString);
        PlayLayer::prepareCreateObjectsFromSetup(levelString);
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        if (!s_autoRun && !Mod::get()->getSettingValue<bool>("scan-on-enter")) return;

        auto& s = s_session;
        s.scan = scanLevel(this, s.levelData);
        s.levelData.clear();
        s.active = true;
        s.verifying = verifyEnabled();
        if (s.verifying) m_isTestMode = true;

        log::info("Scanned {}: {} objects, {} with hitboxes, {} triggers, {} of {} matched to level data, {} unknown types",
            s.scan.levelName, s.scan.totalObjects, s.scan.objects.size(), s.scan.triggers.size(),
            s.scan.source.matched, s.scan.source.inLevelData, s.scan.unknownTypes.size());
        saveJson("scans", fileStem(s.scan), toJson(s.scan));

        if (s_autoRun || Mod::get()->getSettingValue<bool>("show-overlay")) {
            s.overlay = CCDrawNode::create();
            s.overlay->setID("scan-overlay"_spr);
            m_objectLayer->addChild(s.overlay, 10000);
        }
        if (autoPlaying() || (!s_autoRun && !s.verifying && Mod::get()->getSettingValue<bool>("play"))) startPlaying(this, s.scan);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = s_session;
        if (s.layer != this || !s.active || s.finished) return;
        if (s.overlay) drawOverlay(this);
        if (autoPlaying()) {
            s.time += dt;
            if (s.shots < 40 && s.time > 3.f + s.shots * 10.f) saveShot();
        }
        if (!s.verifying) return;

        // The game resets this when a level starts, so keep applying it.
        if (s_autoRun) CCDirector::get()->getScheduler()->setTimeScale(s_autoSpeed);

        s.time += dt;
        // Alternate holding and releasing so more of the level gets touched.
        bool hold = std::fmod(s.time, 1.1f) < 0.45f;
        if (hold != s.holding) {
            s.holding = hold;
            this->handleButton(hold, 1, true);
        }
        if (s_autoRun && s.shots < 4 && s.time > 3.f + s.shots * 12.f) saveShot();
        if (m_player1->getPositionX() > s.scan.endX + 60 || s.time > 300) finishVerification();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto& s = s_session;
        if (s.layer != this || !s.active || !s.verifying || object == m_anticheatSpike) return PlayLayer::destroyPlayer(player, object);

        if (object && isHazard(object->m_objectType)) {
            s.hazardThisStep = true;
            auto& c = s.check;
            ++c.reported;
            auto it = s.scan.index.find(object);
            if (it == s.scan.index.end()) {
                ++c.notInScan;
                ++c.mismatchById[object->m_objectID];
            }
            else {
                auto const& scanned = s.scan.objects[it->second];
                c.hazardsTouched.insert(scanned.uid);
                if (touches(scanned, player, kTolerance)) ++c.explained;
                else if (scanned.canMove) ++c.displaced;
                else ++c.mismatchById[object->m_objectID];
            }
        }
        // Not calling the original keeps the player alive.
    }

    void pauseGame(bool unfocused) {
        if (s_autoRun) return; // keep running when the window loses focus
        PlayLayer::pauseGame(unfocused);
    }

    void levelComplete() {
        if (s_session.layer == this && s_session.active && s_session.verifying) return finishVerification();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        if (s_session.layer == this) {
            if (s_session.active && s_session.verifying) finishVerification();
            s_session = {};
        }
        PlayLayer::onQuit();
    }
};

class $modify(GJBaseGameLayer) {
    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        auto& s = s_session;
        bool checking = s.layer == this && s.active && s.verifying && !s.finished && player == m_player1;
        if (!checking) return GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);

        // Negative tolerance: only count clear overlaps, not grazing edges.
        int touchedId = 0;
        auto rect = player->getObjectRect();
        auto first = std::ranges::lower_bound(s.scan.objects, rect.getMinX() - s.scan.maxWidth, {}, [](auto const& o) { return o.rect.getMinX(); });
        for (auto it = first; it != s.scan.objects.end() && it->rect.getMinX() <= rect.getMaxX(); ++it) {
            if (isHazard(it->type) && !it->canMove && touches(*it, player, -kTolerance)) {
                touchedId = it->id;
                break;
            }
        }
        s.hazardThisStep = false;
        int result = GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
        ++s.check.steps;
        if (touchedId) {
            ++s.check.predicted;
            if (!s.hazardThisStep) {
                ++s.check.unconfirmed;
                ++s.check.unconfirmedById[touchedId];
            }
        }
        return result;
    }
};

// Automatic runs are silent. The game loads its saved volume during startup, so
// this is applied again when the menu and each level open.
static void muteMusic() {
    FMODAudioEngine::sharedEngine()->setBackgroundMusicVolume(0);
}

// Automatic runs use a window: Windows minimizes a fullscreen game when it loses
// focus, and a minimized game stops running.
$on_mod(Loaded) {
    if (Mod::get()->getLaunchArgument("auto-levels")) {
        PlatformToolbox::toggleFullScreen(false, false, false);
        PlatformToolbox::resizeWindow(1280, 720);
        // Switching recreates the graphics context, which loses the shaders.
        CCShaderCache::sharedShaderCache()->reloadDefaultShaders();
        ccGLInvalidateStateCache();
        muteMusic();
    }
}

// Developer option: --geode:leevigarrison-lgtm.geometry-dash-bot.auto-levels=1,2,3
// opens those main levels in verify mode, writes the reports, then exits.
// Add --geode:leevigarrison-lgtm.geometry-dash-bot.auto-speed=3 to run faster,
// or --geode:leevigarrison-lgtm.geometry-dash-bot.auto-record to record physics instead,
// or --geode:leevigarrison-lgtm.geometry-dash-bot.auto-play to find a route and play it.
// With auto-play, auto-runs=N plays each route N times and auto-skip=N leaves out press N, to check that mistakes still kill.
// auto-lag freezes the game at random moments.
class $modify(MenuLayer) {
    bool init() {
        if (Mod::get()->getLaunchArgument("auto-levels")) muteMusic();
        if (!MenuLayer::init()) return false;
        static bool checked = false;
        if (checked) return true;
        checked = true;
        if (auto levels = Mod::get()->getLaunchArgument("auto-levels")) {
            for (auto const& part : utils::string::split(*levels, ",")) {
                if (auto id = utils::numFromString<int>(part)) s_autoLevels.push_back(id.unwrap());
            }
            if (auto speed = Mod::get()->getLaunchArgument("auto-speed")) {
                s_autoSpeed = utils::numFromString<float>(*speed).unwrapOr(1.f);
            }
            if (auto seed = Mod::get()->getLaunchArgument("auto-seed")) {
                s_autoSeed = utils::numFromString<int>(*seed).unwrapOr(1000);
            }
            s_autoRecord = Mod::get()->getLaunchFlag("auto-record");
            s_autoPlay = Mod::get()->getLaunchFlag("auto-play");
            s_autoLag = Mod::get()->getLaunchFlag("auto-lag");
            if (auto runs = Mod::get()->getLaunchArgument("auto-runs")) {
                s_autoRuns = utils::numFromString<int>(*runs).unwrapOr(3);
            }
            if (auto skip = Mod::get()->getLaunchArgument("auto-skip")) {
                s_autoSkip = utils::numFromString<int>(*skip).unwrapOr(-1);
            }
            s_autoRun = !s_autoLevels.empty();
            if (s_autoRun) Loader::get()->queueInMainThread([] { openNextLevel(); });
        }
        return true;
    }
};
