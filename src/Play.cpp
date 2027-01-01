#include "Play.hpp"
#include "AutoRun.hpp"
#include "sim/Pathfinder.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <chrono>
#include <random>
#include <thread>

using namespace geode::prelude;
using namespace gdbot;

namespace {

constexpr float kMaxFrame = 0.1f; // most game time to advance between two drawn frames

struct Player {
    PlayLayer* layer = nullptr;
    std::shared_ptr<std::atomic<bool>> cancel; // stops the search when the level closes
    std::string level;
    sim::Route route;
    std::vector<sim::State> expected; // simulated state after each step
    bool playing = false;
    bool finishing = false;           // past the last object, waiting for the game to end the level
    bool holding = false;
    int step = 0;
    size_t next = 0;                  // next press in the route
    float largestError = 0;           // distance from the simulated position
    double searchSeconds = 0;
    matjson::Value runs = matjson::Value::array();

    ~Player() { if (cancel) *cancel = true; }
};
std::unique_ptr<Player> s_player;

void tell(std::string const& text) {
    log::info("{}", text);
    Notification::create(text, NotificationIcon::Info)->show();
}

// The same mapping as tests/compare.py.
std::optional<sim::Kind> kindOf(ScannedObject const& o) {
    using enum GameObjectType;
    if (o.shape == Shape::OrientedBox || o.canMove) return sim::Kind::Unsupported;
    switch (o.type) {
        case Solid: return sim::Kind::Solid;
        case Hazard: case AnimatedHazard: return sim::Kind::Hazard;
        case YellowJumpPad: return sim::Kind::YellowPad;
        case GravityPad: return sim::Kind::GravityPad;
        case NormalGravityPortal: return sim::Kind::GravityNormal;
        case InverseGravityPortal: return sim::Kind::GravityInverse;
        case PinkJumpPad: return sim::Kind::PinkPad;
        case ShipPortal: return sim::Kind::ShipPortal;
        case CubePortal: return sim::Kind::CubePortal;
        case YellowJumpRing: return sim::Kind::YellowOrb;
        case BallPortal: case UfoPortal: case WavePortal: case RobotPortal:
        case SpiderPortal: case SwingPortal: case DualPortal: case TeleportPortal: return sim::Kind::Exit;
        case SecretCoin: case UserCoin: case Collectible: case SoloPortal:
        case RegularSizePortal: case InverseMirrorPortal: case NormalMirrorPortal: return std::nullopt;
        default: return sim::Kind::Unsupported;
    }
}

sim::Level toLevel(LevelScan const& scan) {
    std::vector<sim::Object> objects;
    for (auto const& o : scan.objects) {
        auto kind = kindOf(o);
        if (!kind) continue;
        sim::Object out;
        out.kind = *kind;
        out.left = o.rect.getMinX();
        out.right = o.rect.getMaxX();
        out.bottom = o.rect.getMinY();
        out.top = o.rect.getMaxY();
        out.x = o.x;
        out.y = o.y;
        out.radius = o.shape == Shape::Circle ? o.radius : 0;
        out.id = o.id;
        out.order = o.uid;
        objects.push_back(out);
    }
    return sim::Level(std::move(objects));
}

bool startsAsPlainCube(PlayLayer* layer) {
    auto s = layer->m_levelSettings;
    return !layer->m_startPosObject && !layer->m_isPracticeMode && s->m_startMode == 0 && s->m_startSpeed == Speed::Normal
        && !s->m_startMini && !s->m_startDual && !s->m_platformerMode && !s->m_isFlipped && !s->m_reverseGameplay;
}

void beginRun() {
    auto& p = *s_player;
    p.step = 0;
    p.next = 0;
    p.holding = false;
    p.finishing = false;
    p.largestError = 0;
    p.playing = true;
}

void restart() {
    if (s_player) s_player->layer->resetLevel(); // the resetLevel hook begins the run
}

void saveReport() {
    auto& p = *s_player;
    auto json = matjson::Value::object();
    json["level_name"] = p.level;
    json["search_seconds"] = p.searchSeconds;
    json["steps_simulated"] = static_cast<double>(p.route.simulated);
    json["route_steps"] = p.route.steps;
    auto presses = matjson::Value::array();
    for (auto const& press : p.route.presses) {
        auto entry = matjson::Value::object();
        entry["start"] = press.start;
        entry["end"] = press.end;
        entry["window"] = press.windowSize;
        presses.push(entry);
    }
    json["presses"] = presses;
    json["runs"] = p.runs;
    auto dir = Mod::get()->getSaveDir() / "plays";
    if (!file::createDirectoryAll(dir)) return log::error("Could not create the plays folder");
    auto path = dir / fmt::format("{}.json", p.layer->m_level->m_levelID.value());
    if (!file::writeString(path, json.dump())) log::error("Could not save the play report");
}

void finishAuto() {
    saveReport();
    Loader::get()->queueInMainThread([] {
        s_player.reset();
        openNextLevel();
    });
}

void endRun(bool survived, int killer, bool completed = false) {
    auto& p = *s_player;
    p.playing = p.finishing = false;
    auto player = p.layer->m_player1;
    auto run = matjson::Value::object();
    run["survived"] = survived;
    run["steps"] = p.step;
    run["x"] = player->getPositionX();
    run["level_completed"] = completed;
    run["saved_percent"] = p.layer->m_level->m_normalPercent.value();
    run["killer_id"] = killer;
    run["largest_error"] = p.largestError;
    p.runs.push(run);
    if (completed) tell(fmt::format("Level complete! Largest error {:.5f}", p.largestError));
    else if (survived) tell(fmt::format("Route complete at x {:.0f}. You have control.", player->getPositionX()));
    else log::warn("Route failed at x {} step {} (object {}), largest error {}", player->getPositionX(), p.step, killer, p.largestError);
    saveReport();
    if (!autoPlaying()) return;
    if (static_cast<int>(p.runs.size()) >= autoRuns()) finishAuto();
    else if (survived) Loader::get()->queueInMainThread([] { restart(); });
    // After a death the game restarts the level itself.
}

void searchDone(sim::Route route, std::vector<sim::State> expected, double seconds) {
    auto& p = *s_player;
    p.route = std::move(route);
    p.expected = std::move(expected);
    p.searchSeconds = seconds;
    if (!p.route.found) {
        tell(fmt::format("No route found. Furthest point: x {:.0f}", p.route.furthestX));
        if (autoPlaying()) finishAuto();
        return;
    }
    tell(fmt::format("Route found in {:.1f} s: {} presses", seconds, p.route.presses.size()));

    auto line = CCDrawNode::create();
    line->setID("route"_spr);
    for (size_t i = 6; i < p.expected.size(); i += 6) {
        auto const& a = p.expected[i - 6];
        auto const& b = p.expected[i];
        line->drawSegment(ccp(a.x, a.y), ccp(b.x, b.y), b.holding ? 2.f : 0.8f, b.holding ? ccColor4F {1, 1, 0, 1} : ccColor4F {1, 1, 1, 0.8f});
    }
    p.layer->m_objectLayer->addChild(line, 10001);
    restart();
}

bool playing(GJBaseGameLayer* layer) { return s_player && s_player->playing && s_player->layer == layer; }

}

void gdbot::startPlaying(PlayLayer* layer, LevelScan const& scan) {
    s_player = std::make_unique<Player>();
    auto& p = *s_player;
    p.layer = layer;
    p.level = scan.levelName;
    p.cancel = std::make_shared<std::atomic<bool>>(false);
    layer->m_isTestMode = true; // the bot's runs must not count as the user's progress

    if (!startsAsPlainCube(layer)) {
        tell("The bot can only play levels that start as a normal cube");
        if (autoPlaying()) finishAuto();
        return;
    }
    tell("Searching for a route...");
    sim::SearchOptions options;
    options.endX = scan.endX;
    options.cancel = p.cancel.get();
    std::thread([level = toLevel(scan), options, cancel = p.cancel] {
        auto start = std::chrono::steady_clock::now();
        auto route = sim::findRoute(level, options);
        auto expected = sim::playRoute(level, route.presses, options);
        double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        Loader::get()->queueInMainThread([cancel, seconds, route = std::move(route), expected = std::move(expected)]() mutable {
            if (!*cancel) searchDone(std::move(route), std::move(expected), seconds);
        });
    }).detach();
}

class $modify(PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        if (s_player && s_player->layer == this && s_player->route.found && !m_isPracticeMode) beginRun();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (autoPlaying() && s_player && s_player->layer == this) {
            CCDirector::get()->getScheduler()->setTimeScale(autoSpeed());
            static std::mt19937 random(1);
            if (autoLag() && random() % 60 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(50 + random() % 400));
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool const alive = !player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (alive && player->m_isDead && s_player && s_player->layer == this && (s_player->playing || s_player->finishing)) endRun(false, object ? object->m_objectID : 0);
    }

    // Only the game decides that a level is complete.
    void levelComplete() {
        bool const ours = s_player && s_player->layer == this && (s_player->finishing || s_player->playing);
        // The end screen would pause the next automatic run.
        if (!ours || !autoPlaying()) PlayLayer::levelComplete();
        if (ours) endRun(true, 0, true);
    }

    void onQuit() {
        if (s_player && s_player->layer == this) s_player.reset();
        PlayLayer::onQuit();
    }
};

class $modify(GJBaseGameLayer) {
    // Landing on some blocks nudges the player sideways by an amount that depends on where
    // the block is drawn. Blocks slide into place as they enter the screen, so after a long
    // freeze the player could land on one that has not arrived yet and leave the route.
    // While the bot plays, a freeze slows the game down instead.
    void update(float dt) {
        GJBaseGameLayer::update(playing(this) ? std::min(dt, kMaxFrame) : dt);
    }

    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (playing(this)) {
            auto& p = *s_player;
            m_queuedButtons.clear(); // the user's own clicks would break the route
            auto const& presses = p.route.presses;
            while (p.next < presses.size() && p.step >= presses[p.next].end) ++p.next;
            bool const hold = p.next < presses.size() && p.step >= presses[p.next].start && !(autoPlaying() && static_cast<int>(p.next) == autoSkip());
            if (hold != p.holding || (p.step == 0 && m_player1->m_jumpBuffered && !hold)) {
                p.holding = hold;
                this->handleButton(hold, 1, true);
            }
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }

    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        int result = GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
        if (!playing(this) || player != m_player1 || player->m_isDead) return result;
        auto& p = *s_player;
        auto const want = p.expected[p.step];
        bool const onTrack = p.largestError < 0.01f;
        p.largestError = std::max({p.largestError, std::abs(player->getPositionX() - want.x), std::abs(player->getPositionY() - want.y)});
        if (onTrack && p.largestError >= 0.01f) {
            log::warn("Left the route at step {}: game ({}, {}) vy {} ground {}, planned ({}, {}) vy {} ground {}, button {}, frame position ({}, {})",
                p.step, player->getPositionX(), player->getPositionY(), player->m_yVelocity, player->m_isOnGround,
                want.x, want.y, want.vy, want.grounded, p.holding, player->m_position.x, player->m_position.y);
        }
        if (++p.step >= static_cast<int>(p.expected.size())) {
            if (p.holding) this->handleButton(false, 1, true);
            if (want.left) endRun(true, 0);
            else {
                p.playing = false;
                p.finishing = true;
            }
        }
        return result;
    }
};
