// Records the real player's physics state on every step, as ground truth for the
// simulator. Only active in developer runs with the auto-record option.
#include "AutoRun.hpp"
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <random>

using namespace geode::prelude;

namespace {

constexpr int kDeathAttempts = 12;  // these end at the first death
constexpr int kIgnoreAttempts = 3;  // then these ignore deaths and reach the end of the level

struct Recorder {
    PlayLayer* layer = nullptr;
    std::string rows;
    int attempt = 0;
    std::vector<std::vector<int>> script; // steps where the button changes, one list per attempt
    int step = 0;
    float dt = 0;
    bool hold = false;
    int nextToggle = 0;
    size_t toggles = 0;
    bool stopped = false; // attempt over, waiting for the reset
    int deathObject = -1; // object ID that killed the player this step, 0 for none given
    // state right after PlayerObject::update, before collisions
    double preX = 0, preY = 0, preVy = 0;
    bool preGround = false;
    std::mt19937 random;
    float endX = 0;
    int idleFrames = 0; // frames without a new step
    int lastStep = 0;

    bool ignoresDeath() const { return !script.empty() || attempt >= kDeathAttempts; }
    int attempts() const { return script.empty() ? kDeathAttempts + kIgnoreAttempts : static_cast<int>(script.size()); }

    void chooseToggle() {
        if (script.empty()) nextToggle = step + (hold ? 1 + random() % 70 : 3 + random() % 150);
        else nextToggle = ++toggles < script[attempt].size() ? script[attempt][toggles] : INT_MAX;
    }

    void startAttempt() {
        random.seed(gdbot::autoSeed() + attempt);
        step = 0;
        hold = false;
        toggles = 0;
        nextToggle = script.empty() ? 20 + random() % 200 : script[attempt].empty() ? INT_MAX : script[attempt][0];
        stopped = false;
        deathObject = -1;
        idleFrames = lastStep = 0;
    }
};
Recorder r;

int modeOf(PlayerObject* p) {
    if (p->m_isShip) return 1;
    if (p->m_isBall) return 2;
    if (p->m_isBird) return 3;
    if (p->m_isDart) return 4;
    if (p->m_isRobot) return 5;
    if (p->m_isSpider) return 6;
    if (p->m_isSwing) return 7;
    return 0;
}

// Optional planned inputs, written by tests/inputs.py. They ignore deaths.
std::vector<std::vector<int>> loadScript(int level) {
    std::vector<std::vector<int>> script;
    auto text = file::readString(Mod::get()->getSaveDir() / "inputs" / fmt::format("{}.txt", level));
    if (!text) return script;
    for (auto const& line : utils::string::split(text.unwrap(), "\n")) {
        std::vector<int> toggles;
        for (auto const& part : utils::string::split(line, " ")) {
            if (auto step = utils::numFromString<int>(part)) toggles.push_back(step.unwrap());
        }
        if (!toggles.empty()) script.push_back(std::move(toggles));
    }
    return script;
}

void saveRows() {
    auto dir = Mod::get()->getSaveDir() / "records";
    if (!file::createDirectoryAll(dir)) return log::error("Could not create the records folder");
    auto path = dir / fmt::format("{}.csv", r.layer->m_level->m_levelID.value());
    if (!file::writeString(path, r.rows)) return log::error("Could not save the recording");
    log::info("Recorded {} attempts of {}", r.attempt + 1, std::string(r.layer->m_level->m_levelName));
}

void endAttempt() {
    log::info("Attempt {} ended at x {} after {} steps", r.attempt, r.layer->m_player1->getPositionX(), r.step);
    r.stopped = true;
    Loader::get()->queueInMainThread([] {
        if (r.attempt + 1 >= r.attempts()) {
            saveRows();
            r = {};
            gdbot::openNextLevel();
        }
        else {
            ++r.attempt;
            r.layer->resetLevel();
            r.startAttempt();
        }
    });
}

bool recording(GJBaseGameLayer* layer) {
    return r.layer && r.layer == layer && !r.stopped;
}

}

class $modify(PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        if (!gdbot::autoRecording()) return;
        r = {};
        r.layer = this;
        r.script = loadScript(m_level->m_levelID.value());
        r.rows = "attempt,step,dt,hold,pre_x,pre_y,pre_vy,pre_ground,x,y,vy,ground,flipped,mode,size,speed,gravity,rotation,dual,died,obj_x,obj_y,node_x,node_y,buffered,touching,was_touching,fall_speed\n";
        m_isTestMode = true;
        for (auto object : CCArrayExt<GameObject*>(m_objects)) {
            if (object->m_objectType != GameObjectType::Decoration) r.endX = std::max<float>(r.endX, object->m_positionX);
        }
        r.startAttempt();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!recording(this)) return;
        CCDirector::get()->getScheduler()->setTimeScale(gdbot::autoSpeed());
        r.idleFrames = r.step == r.lastStep ? r.idleFrames + 1 : 0;
        r.lastStep = r.step;
        // Some attempts never reach the end, for example when the player stops moving.
        if (r.idleFrames > 300 || r.step > 40000) {
            log::warn("Attempt {} stuck at x {} after {} steps", r.attempt, m_player1->getPositionX(), r.step);
            return endAttempt();
        }
        if (m_player1->getPositionX() > r.endX) endAttempt();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (r.layer != this || object == m_anticheatSpike) return PlayLayer::destroyPlayer(player, object);
        if (player == m_player1 && r.deathObject < 0) r.deathObject = object ? object->m_objectID : 0;
    }

    void levelComplete() {
        if (r.layer != this) return PlayLayer::levelComplete();
        if (!r.stopped) endAttempt();
    }
};

class $modify(GJBaseGameLayer) {
    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (recording(this) && r.step >= r.nextToggle) {
            r.hold = !r.hold;
            r.chooseToggle();
            this->handleButton(r.hold, 1, true);
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }

    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        int result = GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
        if (!recording(this) || player != m_player1) return result;
        auto p = player;
        r.rows += fmt::format("{},{},{:.9g},{:d},{:.9g},{:.9g},{:.17g},{:d},{:.9g},{:.9g},{:.17g},{:d},{:d},{},{:.9g},{:.9g},{:.17g},{:.9g},{:d},{},{:.17g},{:.17g},{:.9g},{:.9g},{:d},{:d},{:d},{:.17g}\n",
            r.attempt, r.step, r.dt, r.hold, r.preX, r.preY, r.preVy, r.preGround,
            p->m_position.x, p->m_position.y, p->m_yVelocity, p->m_isOnGround, p->m_isUpsideDown, modeOf(p),
            p->m_vehicleSize, p->m_playerSpeed, p->m_gravity, p->getRotation(), m_gameState.m_isDualMode, r.deathObject,
            p->m_positionX, p->m_positionY, p->getPositionX(), p->getPositionY(), p->m_jumpBuffered,
            p->m_touchingGround, p->m_wasTouchingGround, p->m_fallSpeed);
        ++r.step;
        if (r.deathObject >= 0 && !r.ignoresDeath()) endAttempt();
        r.deathObject = -1;
        return result;
    }
};

class $modify(PlayerObject) {
    void update(float dt) {
        PlayerObject::update(dt);
        if (!r.layer || r.stopped || this != r.layer->m_player1) return;
        r.dt = dt;
        r.preX = m_positionX;
        r.preY = m_positionY;
        r.preVy = m_yVelocity;
        r.preGround = m_isOnGround;
    }
};
