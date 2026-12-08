#pragma once

#include "GameTypes.hpp"

void selectPitTyres(int compound);
void toggleBoxRequest();
bool isInsidePitBox(const glm::vec3& pos, int station);
bool isInsidePitLane(const glm::vec3& pos);
int servicingCarAtStation(int station);
void startPitStop(int carIndex, bool snapToBox);
void resetPitState(int carIndex);
void updateCarPitStop(CarState& state, float dt);
int aiPitCompound(int carIndex, float water);
enum class PitCall { StayOut, Weather, Damage, Wear, Undercut, Extend, EndOvercut, Mandatory };
struct AiPitDecision { PitCall call; int compound; };
AiPitDecision decideAiStop(int carIndex);
bool commitAiPitCall(int carIndex);
void updateAiPitRoute(int carIndex, float dt);
int smartPitCompound(int carIndex, int lapsRemaining, int racePos);
void updatePlayerPitStrategy(float dt);
void acceptPitSuggestion();
void refusePitSuggestion();
bool canFastForwardToPit();
void setFastForwardToPit(bool enabled);
glm::vec3 currentPitSignalColor(int station);
void computePitMechanicTransforms(int station, std::array<glm::mat4, 4>& outTransforms);
