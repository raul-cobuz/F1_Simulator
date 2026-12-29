#pragma once

#include "GameTypes.hpp"

#include <string>

const char* trackCondition(float water);
std::string forecastSummary();
int suggestedTyres();
void initImGui();
std::string formatLapTime(double seconds);
void renderTimingGap(const CarTiming& ahead, const CarTiming& behind);
void renderRaceStatus(const CarState& car);
void renderPitStrategy(bool compact);
void renderWeatherPanel();
void renderRadioBanner();
void renderLiveTiming();
void renderTireTelemetry(const CarState& car);
void renderUI();
void renderPowertrainHud();
void shutdownImGui();
void renderGrandPrix();
void renderRaceAlertsHud();
void renderPauseMenu();
void renderReplayHud();

void resetBroadcastHistory();
void sampleBroadcastHistory();
void renderBroadcastHud();
void updateUiAudioFeedback();
