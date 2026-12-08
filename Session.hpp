#pragma once

#include "GameTypes.hpp"

#include <vector>

void enterDriveMode();
void exitDriveMode();
void resetFocusedCar();
void evaluateLaunch(float revs, double reaction);
void syncHeldDriveKeys();
void enterMenu();
void setPauseMenuOpen(bool open);
void restartCurrentSession();
void retireCar(int carIndex, const char* reason = "Retired");
void startQualifyingRound(int round);
void startQualifying(GridMode mode);
void simulateRemainingQualiRound(int round, std::vector<int>& survivors);
void finishQualifyingRound();
void startSession(bool practice, bool resetGridOrder = true);
void sessionTick();
std::array<int, CAR_COUNT> finalClassification();
