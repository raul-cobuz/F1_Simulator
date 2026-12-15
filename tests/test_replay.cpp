#include "Game.hpp"

#include <cmath>

namespace {
int failures = 0;

void check(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void recordOnTrack(float start, int ticks) {
    for (int tick = 0; tick <= ticks; ++tick) {
        glm::vec3 tangent;
        const glm::vec3 position = samplePath(start + 48.f * tick * FIXED_DT, tangent);
        cars[0].yaw = std::atan2(-tangent.z, tangent.x);
        cars[0].pose = buildCarPose(position, cars[0].yaw, 0.f, 0.f);
        Replay::recordTick(phase);
    }
}
}

int main() {
    phase = SessionPhase::Practice;
    carsMoving = true;
    focusedCar = 0;
    selectedCircuit = 0;
    loadSceneCoords();
    buildPath();
    check(!Replay::canStart(), "empty history cannot start playback");

    recordOnTrack(lapLength - 500.f, 16 * 120);
    const glm::vec3 finalPosition(cars[0].pose[3]);
    const glm::vec3 liveCamera = myCamera.getPosition();
    check(std::abs(Replay::duration() - 12.f) < 0.001f, "buffer keeps exactly the most recent 12 seconds");
    pauseMenuOpen = true;
    keyboardCallback(nullptr, GLFW_KEY_F4, 0, GLFW_PRESS, 0);
    check(Replay::active(), "F4 starts playback even from pause menu");
    check(glm::distance(glm::vec3(Replay::sceneCars()[0].renderPose[3]), finalPosition) > 30.f,
          "playback begins at an earlier pose");
    const int firstCamera = Replay::cameraNumber();
    Replay::seek(4.f);
    check(Replay::cameraNumber() != firstCamera, "shots cut to a different camera as the car advances");
    Replay::setSlowMotion(true);
    Replay::update(1.f);
    check(std::abs(Replay::elapsed() - 4.5f) < 0.001f, "half-speed advances the replay clock by half");
    Replay::togglePlayback();
    Replay::update(1.f);
    check(std::abs(Replay::elapsed() - 4.5f) < 0.001f, "pausing freezes the replay clock");
    keyboardCallback(nullptr, GLFW_KEY_RIGHT, 0, GLFW_PRESS, 0);
    check(std::abs(Replay::elapsed() - 6.5f) < 0.001f, "arrow keys seek in the clip");
    Replay::seek(Replay::duration());
    check(glm::distance(glm::vec3(Replay::sceneCars()[0].renderPose[3]), finalPosition) < 0.01f,
          "timeline can seek to the newest captured position");
    keyboardCallback(nullptr, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
    check(!Replay::active() && pauseMenuOpen && phase == SessionPhase::Practice,
          "return restores the paused practice session");
    check(glm::distance(glm::vec3(cars[0].pose[3]), finalPosition) < 0.01f &&
          glm::distance(myCamera.getPosition(), liveCamera) < 0.01f, "live car and camera are preserved");

    Replay::clear();
    pauseMenuOpen = false;
    selectedCircuit = 2;
    loadSceneCoords();
    buildPath();
    const float tunnelMiddle = (coords.tvTunnel[0] + coords.tvTunnel[1]) * 0.5f * lapLength;
    recordOnTrack(tunnelMiddle, 120);
    Replay::start();
    const glm::vec3 eye = myCamera.getPosition();
    const glm::vec3 track = lanePoint(nearestSplineDistance(eye), 0.f);
    check(Replay::active() && coords.tvTunnel[0] > 0.f && eye.y > track.y && eye.y < track.y + 5.2f,
          "Monaco uses a trackside shot below the tunnel roof");
    Replay::clear();
    check(!Replay::active() && !Replay::canStart(), "clearing a session discards old footage");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
