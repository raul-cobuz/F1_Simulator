#pragma once
#include "GameTypes.hpp"

enum class ControlFlag { Green, VSC, SafetyCar, Returning, Red };
struct RaceControl {
    ControlFlag flag = ControlFlag::Green;
    double elapsed = 0, clearTime = 0, restartTime = 0, paceDistance = 0;
    std::array<float,CAR_COUNT> limits{}, incidentTime{}, vscDelta{};
    std::array<int,CAR_COUNT> infringements{};
    std::array<bool,CAR_COUNT> outside{}, blue{};
};
extern RaceControl control;
bool neutralised();
bool pitEntryClosed();
void setControlFlag(ControlFlag flag);
void updateRaceControl(float dt);
void restartSuspendedRace();
glm::mat4 safetyCarPose();
