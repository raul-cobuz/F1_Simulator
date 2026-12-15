#pragma once

#include "GameTypes.hpp"

namespace Replay {
struct Scene {
    SessionPhase phase = SessionPhase::Menu;
    float rain = 0.f;
    float wetness = 0.f;
    float skyHour = 12.f;
    int startLights = 0;
    bool safetyCarVisible = false;
    glm::mat4 safetyCar{1.f};
    double raceClock = 0.0;
};

void clear();
void recordTick(SessionPhase tickPhase);
bool canStart();
bool active();
void start();
void stop();
void update(float dt);
void seek(float seconds);
void togglePlayback();
void setSlowMotion(bool slow);

float elapsed();
float duration();
bool playing();
bool slowMotion();
int driver();
int cameraNumber();
float fieldOfView();
const Scene& scene();
const std::array<CarState, CAR_COUNT>& sceneCars();
}
