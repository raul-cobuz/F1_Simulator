#include "Game.hpp"

#include <deque>

namespace Replay {
namespace {
constexpr int ticksPerSample = 4;
constexpr float sampleInterval = FIXED_DT * ticksPerSample;
constexpr int samplesInClip = 12 * 30 + 1;

struct Frame {
    Scene scene;
    std::array<CarState, CAR_COUNT> cars;
};

struct TvCamera {
    float distance;
    glm::vec3 eye;
    bool inTunnel;
};

std::deque<Frame> history;
std::array<CarState, CAR_COUNT> playbackCars;
Scene playbackScene;
std::vector<TvCamera> cameras;
int ticksUntilSample = 0;
int focus = 0;
int currentCamera = -1;
float playhead = 0.f;
float cameraFov = 40.f;
bool watching = false;
bool running = false;
bool halfSpeed = false;
bool previousCursorMode = false;
glm::vec3 cameraAim(0.f);
gps::Camera previousCamera({0.f, 1.f, 0.f}, {0.f, 1.f, 1.f}, {0.f, 1.f, 0.f});

bool inTunnel(float distance) {
    const float fraction = wrapSplineDistance(distance) / lapLength;
    return fraction >= coords.tvTunnel[0] && fraction < coords.tvTunnel[1];
}

float circuitGap(float first, float second) {
    const float gap = std::abs(first - second);
    return std::min(gap, lapLength - gap);
}

bool shotObstructed(const glm::vec3& eye, const glm::vec3& target) {
    const glm::vec3 ray = target - eye;
    for (const Aabb& box : colliders) {
        float entry = 0.f;
        float exit = 1.f;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(ray[axis]) < 0.0001f) {
                if (eye[axis] >= box.min[axis] && eye[axis] <= box.max[axis]) continue;
                entry = 1.f;
                exit = 0.f;
                break;
            }
            const float near = (box.min[axis] - eye[axis]) / ray[axis];
            const float far = (box.max[axis] - eye[axis]) / ray[axis];
            entry = std::max(entry, std::min(near, far));
            exit = std::min(exit, std::max(near, far));
            if (entry > exit) break;
        }
        // Ignore contacts at the subject, e.g. when a car is against a wall.
        if (entry <= exit && entry < 0.97f) return true;
    }
    return false;
}

void buildCameras() {
    cameras.clear();
    const int count = std::max(1, static_cast<int>(std::ceil(lapLength / 60.f)));
    for (int i = 0; i < count; ++i) {
        const float distance = lapLength * (i + 0.5f) / count;
        const bool covered = inTunnel(distance);
        const float offset = trackHalfWidth + (covered ? -1.1f : (hasElevation ? 1.65f : 5.5f));
        const float preferredSide = i % 2 == 0 ? 1.f : -1.f;
        const glm::vec3 height(0.f, covered ? 3.2f : (hasElevation ? 4.5f : 5.6f), 0.f);
        glm::vec3 eye = lanePoint(distance, preferredSide * offset) + height;
        if (cameraBlocked(eye)) {
            eye = lanePoint(distance, -preferredSide * offset) + height;
            if (cameraBlocked(eye))
                eye = lanePoint(distance, preferredSide * (trackHalfWidth - 1.1f)) + height;
        }
        cameras.push_back({distance, eye, covered});
    }
}

// Use the same transform interpolation as live rendering, with previous wheel
// angles unwrapped for the larger time step between replay samples.
void buildPlaybackCars(const Frame& earlier, const Frame& later, float fraction) {
    for (int i = 0; i < CAR_COUNT; ++i) {
        const CarState& first = earlier.cars[i];
        const CarState& next = later.cars[i];
        CarState& car = playbackCars[i];
        const bool repositioned = glm::distance(glm::vec3(first.pose[3]), glm::vec3(next.pose[3])) > 15.f;
        car = next;
        car.prev = captureCarSnapshot(repositioned ? next : first);
        for (size_t wheel = 0; wheel < car.wheelSpin.size(); ++wheel)
            car.wheelSpin[wheel] = car.prev.wheelSpin[wheel] + wrapAngle(next.wheelSpin[wheel] - car.prev.wheelSpin[wheel]);
        interpolateCarRenderState(car, repositioned ? 1.f : fraction);
        if (!repositioned) {
            car.retired = first.retired;
            car.frontWingDamage = first.frontWingDamage;
            car.tireCompound = first.tireCompound;
            car.pitStopActive = first.pitStopActive;
            car.pitStopTimer = glm::mix(first.pitStopTimer, next.pitStopTimer, fraction);
            car.speed = glm::mix(first.speed, next.speed, fraction);
            car.velocity = glm::mix(first.velocity, next.velocity, fraction);
            car.rpm = glm::mix(first.rpm, next.rpm, fraction);
        }
    }
}

void sample(float dt, bool cut) {
    const float frameIndex = playhead / sampleInterval;
    const size_t last = history.size() - 1;
    const size_t index = playhead >= duration() ? last : static_cast<size_t>(frameIndex);
    const Frame& earlier = history[index];
    const Frame& later = history[std::min(index + 1, last)];
    const float fraction = index == last ? 0.f : frameIndex - static_cast<float>(index);
    playbackScene = earlier.scene;
    playbackScene.rain = glm::mix(earlier.scene.rain, later.scene.rain, fraction);
    playbackScene.wetness = glm::mix(earlier.scene.wetness, later.scene.wetness, fraction);
    buildPlaybackCars(earlier, later, fraction);

    const CarState& car = playbackCars[focus];
    glm::vec3 desiredAim = glm::vec3(car.renderPose[3]) + glm::vec3(0.f, 0.85f, 0.f);
    const float distance = nearestSplineDistance(desiredAim);
    const bool covered = inTunnel(distance);
    int best = 0;
    float bestCost = lapLength;
    for (int i = 0; i < static_cast<int>(cameras.size()); ++i) {
        const TvCamera& candidate = cameras[i];
        // Prefer coverage on the same side of each tunnel portal and give the
        // current camera a margin so shots don't alternate at their boundary.
        const float gap = circuitGap(distance, candidate.distance);
        if (gap > 110.f) continue;
        float cost = gap + (candidate.inTunnel != covered ? 140.f : 0.f);
        if (!cut && currentCamera == i) cost -= 10.f;
        if (cost >= bestCost) continue;
        if (shotObstructed(candidate.eye, desiredAim)) cost += 65.f;
        if (cost < bestCost) {
            best = i;
            bestCost = cost;
        }
    }
    const glm::vec3 eye = cameras[best].eye;
    const float targetFov = glm::clamp(54.f - glm::distance(eye, desiredAim) * 0.48f, 25.f, 55.f);
    if (cut || currentCamera != best) {
        cameraAim = desiredAim;
        cameraFov = targetFov;
        taaFirstFrame = true;
        std::fill(rainParticles.begin(), rainParticles.end(), RainParticle{});
        sprayAccumulator.fill(0.f);
    } else {
        const float blend = 1.f - std::exp(-20.f * dt);
        cameraAim = glm::mix(cameraAim, desiredAim, blend);
        cameraFov = glm::mix(cameraFov, targetFov, blend);
    }
    currentCamera = best;
    myCamera.setView(eye, cameraAim);
    view = myCamera.getViewMatrix();
}
}

void clear() {
    if (watching) stop();
    history.clear();
    cameras.clear();
    ticksUntilSample = 0;
}

void recordTick(SessionPhase tickPhase) {
    if (watching || pauseMenuOpen || lapLength <= 0.f) return;
    if (tickPhase != SessionPhase::Grid && tickPhase != SessionPhase::Practice &&
        tickPhase != SessionPhase::Qualifying && tickPhase != SessionPhase::Racing) return;
    if (!carsMoving && tickPhase != SessionPhase::Grid) return;
    if (ticksUntilSample > 0) {
        --ticksUntilSample;
        return;
    }
    ticksUntilSample = ticksPerSample - 1;
    const bool safetyCar = control.flag == ControlFlag::SafetyCar || control.flag == ControlFlag::Returning;
    Scene recorded{tickPhase, weather.rain, trackWetness, skyTime, litStartLights, safetyCar,
                   safetyCar ? safetyCarPose() : glm::mat4(1.f), raceTime};
    if (history.size() == samplesInClip) history.pop_front();
    history.push_back({recorded, cars});
}

bool canStart() {
    return lapLength > 0.f && history.size() > 1 &&
           (phase == SessionPhase::Practice || phase == SessionPhase::Racing ||
            phase == SessionPhase::Qualifying || phase == SessionPhase::Grid ||
            phase == SessionPhase::Finished || phase == SessionPhase::QualiResults);
}

bool active() { return watching; }

void start() {
    if (watching || !canStart()) return;
    focus = focusedCar;
    previousCamera = myCamera;
    previousCursorMode = cursorDisabled;
    cursorDisabled = false;
    if (auto* window = myWindow.getWindow()) glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    watching = running = true;
    halfSpeed = false;
    buildCameras();
    seek(0.f);
}

void stop() {
    if (!watching) return;
    watching = running = false;
    myCamera = previousCamera;
    view = myCamera.getViewMatrix();
    cursorDisabled = previousCursorMode;
    if (auto* window = myWindow.getWindow()) {
        glfwSetInputMode(window, GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        ignoreMouseUntil = glfwGetTime() + 0.25;
    }
    if (!pauseMenuOpen) syncHeldDriveKeys();
    firstMouse = taaFirstFrame = true;
    std::fill(rainParticles.begin(), rainParticles.end(), RainParticle{});
    sprayAccumulator.fill(0.f);
}

void update(float dt) {
    if (!watching || !running) return;
    const float playbackDt = dt * (halfSpeed ? 0.5f : 1.f);
    playhead = std::min(playhead + playbackDt, duration());
    sample(playbackDt, false);
    if (playhead >= duration()) running = false;
}

void seek(float seconds) {
    if (!watching) return;
    playhead = std::clamp(seconds, 0.f, duration());
    sample(0.f, true);
}

void togglePlayback() {
    if (!watching) return;
    if (!running && playhead >= duration()) seek(0.f);
    running = !running;
}

void setSlowMotion(bool slow) { halfSpeed = slow; }
float elapsed() { return playhead; }
float duration() { return history.empty() ? 0.f : (history.size() - 1) * sampleInterval; }
bool playing() { return running; }
bool slowMotion() { return halfSpeed; }
int driver() { return focus; }
int cameraNumber() { return currentCamera + 1; }
float fieldOfView() { return cameraFov; }
const Scene& scene() { return playbackScene; }
const std::array<CarState, CAR_COUNT>& sceneCars() { return watching ? playbackCars : cars; }
}
