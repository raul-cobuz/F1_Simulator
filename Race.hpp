#pragma once

#include "GameTypes.hpp"

size_t sectorAt(double t);
bool isYellow(const CarState& car);
bool drsAllowed(const CarState& car);
double forwardLapGap(double from, double to);
std::array<int, CAR_COUNT> raceOrder();
double raceInterval(const CarTiming& ahead, const CarTiming& behind);
const CarState* yellowCarAhead(const CarState& car);
void updateCars(float dt);
void recordTimingSegment(CarTiming& timing, double fromT, double toT, double fromTime, double toTime);
void updateRaceTiming(double dt);
double liveLapDelta(const CarTiming& timing);
double lapsRemaining(const CarState& car);
float fuelLapsMargin(const CarState& car);
EngineMode chooseAiEngineMode(const CarState& car, bool fighting);
void requestRadioReport();
void addRacePenalty(CarState& car, RacePenalty reason);
bool crossedForward(const CarState& car, double gate);
void updateRaceRules(float dt);
void updateTrackWetness(float dt);
