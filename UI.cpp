#include "Graphics.hpp"
#include "Performance.hpp"
#include "Game.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

const char* trackCondition(float water) {
    if (water >= 0.60f) return "Wet";
    if (water >= 0.10f) return "Damp";
    return "Dry";
}

std::string forecastSummary() {
    const auto& next = forecast.front();
    char summary[112];
    std::snprintf(summary, sizeof(summary), "Next 30s: %s, rain %.0f%%, %s track.",
                  weatherNames[static_cast<int>(next.phase)], next.meanRain * 100, trackCondition(next.endWetness));
    return summary;
}

int suggestedTyres() {
    int rem = phase == SessionPhase::Racing
        ? std::max(1, raceLaps - std::max(0, cars[focusedCar].timing.completedLaps) - 1)
        : 6;
    return smartPitCompound(focusedCar, rem, 1);
}

void initImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(myWindow.getWindow(), true);
    ImGui_ImplOpenGL3_Init("#version 410");
}

std::string formatLapTime(double seconds) {
    if (!std::isfinite(seconds)) return "--";
    long long millis = std::llround(seconds * 1000.0);
    char text[32];
    std::snprintf(text, sizeof(text), "%lld:%02lld.%03lld", millis / 60000, millis / 1000 % 60, millis % 1000);
    return text;
}

void renderTimingGap(const CarTiming& ahead, const CarTiming& behind) {
    double laps = ahead.raceProgress() - behind.raceProgress();
    int wholeLaps = static_cast<int>(laps);
    if (wholeLaps > 0) {
        ImGui::Text("+%d %s", wholeLaps, wholeLaps == 1 ? "Lap" : "Laps");
        return;
    }

    double interval = raceInterval(ahead, behind);
    if (std::isfinite(interval)) ImGui::Text("+%.3f", interval);
    else ImGui::TextUnformatted("--");
}

void renderRaceStatus(const CarState& car) {
    const ImVec4 yellow(1.0f, 0.83f, 0.35f, 1.0f);
    const ImVec4 green(0.40f, 0.90f, 0.60f, 1.0f);
    const RaceRules& rules = car.rules;
    if (rules.drsActive) ImGui::TextColored(green, "DRS Active");
    else if (rules.drsAvailable) ImGui::TextColored(green, "DRS Available");
    else ImGui::TextDisabled("DRS Unavailable");
    ImGui::SameLine();
    ImGui::Text("| ERS %.0f%%%s", rules.battery * 100.0f, rules.boosting ? " BOOST" : "");
    ImGui::SameLine();
    const EngineModeInfo& eng = engineModeInfo(car.engineMode);
    ImVec4 engCol = car.engineMode == EngineMode::Save ? ImVec4(0.35f, 0.88f, 1.0f, 1.0f)
                  : car.engineMode == EngineMode::Push ? ImVec4(1.0f, 0.50f, 0.25f, 1.0f)
                                                       : ImVec4(0.85f, 0.88f, 0.92f, 1.0f);
    ImGui::TextColored(engCol, "| %s", eng.shortName);
    if (car.manual) {
        ImGui::SameLine();
        if (pitAssistMode == PitAssistMode::Assisted) {
            ImGui::TextColored(green, "| PIT ASSIST");
        } else {
            ImGui::Text("| PIT LIM %s", rules.pitLimiter ? "ON" : "OFF");
        }
    } else if (isPitting(car)) {
        ImGui::SameLine();
        ImGui::TextUnformatted("| PIT LIM AUTO");
    }

    if (hasPuncture(car)) ImGui::TextColored(yellow, "PUNCTURE  |  Box for tyres");
    if (car.frontWingDamage >= 1.f) ImGui::TextColored(yellow, "FRONT WING LOST  |  Box for replacement");
    ImGui::TextUnformatted("Flags");
    for (size_t sector = 0; sector < yellowHold.size(); ++sector) {
        ImGui::SameLine();
        if (yellowHold[sector] > 0.0f) ImGui::TextColored(yellow, "S%zu YELLOW", sector + 1);
        else ImGui::TextDisabled("S%zu", sector + 1);
    }
    ImGui::SameLine();
    const char* reason = rules.lastPenalty == RacePenalty::YellowPass ? "Yellow pass"
                       : rules.lastPenalty == RacePenalty::JumpStart  ? "Jump start"
                       : rules.lastPenalty == RacePenalty::TrackLimits ? "Track limits"
                       : rules.lastPenalty == RacePenalty::ClosedPit ? "Closed pit entry" : "Pit speeding";
    if (rules.penaltyHold > 0.0f && car.pitStopActive) {
        ImGui::TextColored(yellow, "| Serving %.1f s", rules.penaltyHold);
    } else if (rules.penaltyPending > 0.0f) {
        ImGui::TextColored(yellow, "| +%.0f s pending (%s)", rules.penaltyPending, reason);
    } else {
        ImGui::TextDisabled("| No pending penalty");
    }
    if (rules.penaltyTotal > 0.0f) {
        ImGui::SameLine();
        ImGui::TextDisabled("| +%.0f s total", rules.penaltyTotal);
    }
}

void renderPitStrategy(bool compact) {
    auto& car = cars[focusedCar];
    ImGui::Text("On car: %s | Wear %.0f%%", TIRE_COMPOUNDS[car.tireCompound].name, averageTireWear(car) * 100);
    ImGui::BeginDisabled(car.pitStopActive);
    ImGui::SetNextItemWidth(125.0f);
    if (ImGui::BeginCombo("Next Pit Tyre Compound", TIRE_COMPOUNDS[car.nextTireCompound].name)) {
        for (size_t i = 0; i < TIRE_COMPOUNDS.size(); ++i) {
            bool selected = static_cast<int>(i) == car.nextTireCompound;
            if (ImGui::Selectable(TIRE_COMPOUNDS[i].name, selected)) selectPitTyres(static_cast<int>(i));
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (compact) ImGui::SameLine();
    ImGui::BeginDisabled(car.pitStopActive || car.pitRoute != PitRoute::Racing);
    if (ImGui::Button(car.boxRequested ? "Box confirmed (Y) - cancel" : "Box This Lap (Y)")) toggleBoxRequest();
    ImGui::EndDisabled();
    if (pitSuggestion.active) {
        const auto& sug = TIRE_COMPOUNDS[pitSuggestion.compound];
        ImGui::TextColored(ImVec4(sug.color.r, sug.color.g, sug.color.b, 1.0f),
                           "Crew Suggests: %s", sug.name);
        ImGui::SameLine();
        if (ImGui::SmallButton("Accept (Y)")) acceptPitSuggestion();
        ImGui::SameLine();
        if (ImGui::SmallButton("Refuse (6)")) refusePitSuggestion();
    }
}

void renderWeatherPanel() {
    int mode = weather.dynamic ? 0 : 1;
    if (ImGui::Combo("Director", &mode, "Dynamic\0Manual Override\0")) {
        weather.manualPhase = weather.phase();
        weather.dynamic = mode == 0;
        forecast = weather.forecast();
    }
    if (weather.dynamic) {
        if (ImGui::SliderFloat("Weather speed", &weather.rate, 0.25f, 4.0f, "%.2fx")) forecast = weather.forecast();
    } else {
        int phase = static_cast<int>(weather.manualPhase);
        if (ImGui::Combo("Force weather", &phase, weatherNames.data(), static_cast<int>(weatherNames.size()))) {
            weather.manualPhase = static_cast<WeatherPhase>(phase);
            forecast = weather.forecast();
        }
    }
    ImGui::Text("%s | Rain %.0f%% | Track water %.0f%%", weatherNames[static_cast<int>(weather.phase())],
                weather.rain * 100, trackWetness * 100);
    if (ImGui::BeginTable("Forecast", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (const char* label : {"Next (min:sec)", "Trend at end", "Avg rain", "Track water"}) ImGui::TableSetupColumn(label);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < forecast.size(); ++i) {
            int from = static_cast<int>(i) * 30;
            int to = from + 30;
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::Text("%d:%02d - %d:%02d", from / 60, from % 60, to / 60, to % 60);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(weatherNames[static_cast<int>(forecast[i].phase)]);
            ImGui::TableNextColumn(); ImGui::Text("%.0f%%", forecast[i].meanRain * 100);
            ImGui::TableNextColumn(); ImGui::Text("%s %.0f%%", trackCondition(forecast[i].endWetness), forecast[i].endWetness * 100);
        }
        ImGui::EndTable();
    }
    ImGui::Text("Suggested tyres: %s", TIRE_COMPOUNDS[suggestedTyres()].name);
}

void renderRadioBanner() {
    pitSelectionNotice = std::max(0.0f, pitSelectionNotice - deltaTime);
    if (pitSelectionNotice > 0.0f && !(showLiveTiming && (followView != FollowView::Free) && !cameraTour)) {
        const auto size = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos(ImVec2(size.x - 12, 12), ImGuiCond_Always, ImVec2(1, 0));
        ImGui::Begin("##PreparedTyres", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::Text("Next Pit Tyres  %s", TIRE_COMPOUNDS[cars[focusedCar].nextTireCompound].name);
        ImGui::End();
    }
    if (radioChannel.transmission.empty()) return;
    auto size = ImGui::GetIO().DisplaySize;
    bool dashVisible = driveMode && (phase == SessionPhase::Qualifying || phase == SessionPhase::Racing || phase == SessionPhase::Practice);
    ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, size.y - (dashVisible ? 122.0f : 22.0f)), ImGuiCond_Always, ImVec2(0.5f, 1));
    float width = std::min(530.0f, size.x - 24.0f);
    ImGui::SetNextWindowSize(ImVec2(width, 0));
    ImGui::SetNextWindowBgAlpha(0.92f);
    ImGui::Begin("##TeamRadio", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextColored(ImVec4(0.35f, 0.93f, 0.62f, 1), "ON AIR");
    ImGui::SameLine();
    const auto& radioDriver = CAR_SETUPS[focusedCar];
    ImGui::Text("TEAM RADIO  /  #%d %s (%s)", radioDriver.driverNumber, radioDriver.driverName,
                TEAMS[radioDriver.teamIndex].name);
    ImGui::TextWrapped("%s", radioChannel.transmission.c_str());
    ImGui::End();
}

void renderLiveTiming() {
    if (!showLiveTiming || cameraTour || (followView == FollowView::Free)) return;

    const ImVec4 purple(0.82f, 0.54f, 1.0f, 1.0f);
    const ImVec4 green(0.40f, 0.90f, 0.60f, 1.0f);
    const ImVec4 yellow(1.0f, 0.83f, 0.35f, 1.0f);

    const auto order = raceOrder();
    const auto& focusCar = cars[focusedCar];
    const auto& focus = focusCar.timing;
    const auto displaySize = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(displaySize.x - 12.0f, 12.0f),
                            ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    const float overlaySpace = Performance::overlay && showUI ? 265.f : 0.f;
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f),
                                        ImVec2(displaySize.x - 24.f, std::max(140.f, displaySize.y - 24.f - overlaySpace)));
    ImGui::SetNextWindowBgAlpha(0.90f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    if (!showUI) flags |= ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("Live Timing / Leaderboard", showUI ? &showLiveTiming : nullptr, flags)) {
        const auto& focusSetup = CAR_SETUPS[focusedCar];
        ImGui::Text("#%d %s (%s)  Lap %d  %s", focusSetup.driverNumber, focusSetup.driverName,
                    TEAMS[focusCar.teamIndex].name, std::max(1, focus.completedLaps + 1),
                    formatLapTime(raceTime - focus.lapStartedAt).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("|  Last Lap %s", formatLapTime(focus.lastLap).c_str());
        ImGui::TextColored(purple, "Session Best %s", formatLapTime(sessionBestLap).c_str());
        int allTimeCompound = -1;
        LapRecord allTimeRec = personalRecords.overallBest(circuitCatalog()[selectedCircuit].name, &allTimeCompound);
        if (std::isfinite(allTimeRec.lapTime)) {
            ImGui::SameLine();
            ImGui::TextDisabled("|  All-Time PB %s (%s)",
                                formatLapTime(allTimeRec.lapTime).c_str(),
                                TIRE_COMPOUNDS[std::clamp(allTimeCompound, 0, 4)].name);
        }
        ImGui::SameLine();
        double delta = liveLapDelta(focus);
        if (std::isfinite(delta)) {
            ImGui::TextColored(delta <= 0.0 ? green : yellow, "|  Live Delta %+.3f s", delta);
        } else {
            ImGui::TextDisabled("|  Live Delta --");
        }
        ImGui::TextDisabled("%s", currentModeLabel());
        renderRaceStatus(focusCar);
        renderPitStrategy(true);

        float maxTableHeight = std::max(180.0f, displaySize.y - 230.0f);
        float wantedTableHeight = (CAR_COUNT + 1) * (ImGui::GetTextLineHeightWithSpacing() + 2.0f) + 6.0f;
        bool scrollTable = wantedTableHeight > maxTableHeight;
        ImGuiTableFlags tableFlags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg |
                                    ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_NoSavedSettings;
        if (scrollTable) tableFlags |= ImGuiTableFlags_ScrollY;
        if (ImGui::BeginTable("Timing", 9, tableFlags, ImVec2(0.0f, scrollTable ? maxTableHeight : 0.0f))) {
            ImGui::TableSetupColumn("P", 0, ImGui::CalcTextSize("20").x);
            ImGui::TableSetupColumn("Driver / Team", 0, ImGui::CalcTextSize("#27 N. Hulkenberg (AUD)").x);
            ImGui::TableSetupColumn("Tire wear", 0, ImGui::CalcTextSize("Medium 100%").x);
            ImGui::TableSetupColumn("Gap (s)", 0, ImGui::CalcTextSize("+99 Laps").x);
            ImGui::TableSetupColumn("Int (s)", 0, ImGui::CalcTextSize("+99 Laps").x);
            for (const char* sector : {"S1", "S2", "S3"}) {
                ImGui::TableSetupColumn(sector, 0, ImGui::CalcTextSize("99.999").x);
            }
            ImGui::TableSetupColumn("Best Lap", 0, ImGui::CalcTextSize("9:59.999").x);
            if (scrollTable) ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableHeadersRow();

            for (int row = 0; row < CAR_COUNT; ++row) {
                int index = order[row];
                const CarState& car = cars[index];
                const CarTiming& timing = car.timing;
                const auto& setup = CAR_SETUPS[index];
                const auto& team = TEAMS[car.teamIndex];
                const auto& tire = TIRE_COMPOUNDS[car.tireCompound];
                std::string_view tireName(tire.name);
                tireName = tireName.substr(0, tireName.find(' '));

                ImGui::TableNextRow();
                if (index == focusedCar) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(53, 89, 128, 100));
                }
                ImGui::TableNextColumn();
                if (car.disqualified) ImGui::TextColored(ImVec4(1.0f, 0.24f, 0.20f, 1.0f), "DSQ");
                else if (car.retired) ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.26f, 1.0f), "OUT");
                else ImGui::Text("%d", row + 1);
                ImGui::TableNextColumn();
                ImVec4 teamColor(team.uiColor.r, team.uiColor.g, team.uiColor.b, car.retired ? 0.50f : 1.0f);
                char carLabel[64];
                std::snprintf(carLabel, sizeof(carLabel), "#%d %s (%s)",
                              setup.driverNumber, setup.shortName, team.shortCode);
                ImGui::PushStyleColor(ImGuiCol_Text, teamColor);
                if (ImGui::Selectable(carLabel, index == focusedCar, ImGuiSelectableFlags_None) && showUI && !driveMode && index != focusedCar) {
                    focusedCar = index;
                    radioChannel.changeDriver();
                    if (followView == FollowView::Chase) snapChaseCamera();
                }
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                if (car.retired) {
                    ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.26f, 1.0f), "DNF");
                } else {
                    ImGui::TextColored(ImVec4(tire.color.r, tire.color.g, tire.color.b, 1.0f), "%.*s %.0f%%",
                                       static_cast<int>(tireName.size()), tireName.data(), averageTireWear(car) * 100.0f);
                }
                ImGui::TableNextColumn();
                if (car.retired) ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.26f, 1.0f), "DNF");
                else if (row == 0) ImGui::TextUnformatted("Leader");
                else renderTimingGap(cars[order[0]].timing, timing);
                ImGui::TableNextColumn();
                if (car.retired) ImGui::TextDisabled("--");
                else if (row == 0) ImGui::TextUnformatted("--");
                else renderTimingGap(cars[order[row - 1]].timing, timing);
                for (size_t s = 0; s < timing.sectors.size(); ++s) {
                    ImGui::TableNextColumn();
                    const SectorTiming& sector = timing.sectors[s];
                    if (std::isfinite(sector.last)) {
                        const ImVec4& color = sector.last == sessionBestSectors[s] ? purple
                                              : (sector.wasPersonalBest ? green : yellow);
                        ImGui::TextColored(color, "%.3f", sector.last);
                    } else {
                        ImGui::TextDisabled("--");
                    }
                }
                ImGui::TableNextColumn();
                std::string best = formatLapTime(timing.bestLap);
                if (std::isfinite(timing.bestLap) && timing.bestLap == sessionBestLap) {
                    ImGui::TextColored(purple, "%s", best.c_str());
                } else {
                    ImGui::TextUnformatted(best.c_str());
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void renderTireTelemetry(const CarState& car) {
    const auto& compound = TIRE_COMPOUNDS[car.tireCompound];
    ImGui::Text("%s | Optimal %.0f-%.0f C", compound.name, compound.thermal.optimalMin, compound.thermal.optimalMax);
    auto temperature = [&](float value) {
        ImVec4 color(0.38f, 0.86f, 0.52f, 1.0f);
        if (value < compound.thermal.optimalMin) color = ImVec4(0.43f, 0.70f, 1.0f, 1.0f);
        if (value > compound.thermal.optimalMax) color = ImVec4(1.0f, 0.42f, 0.36f, 1.0f);
        ImGui::TextColored(color, "%.0f", value);
    };

    ImGui::Text("Front wing %.0f%% damaged%s  |  Floor %.0f%% damaged",
                100*car.frontWingDamage, car.frontWingDamage >= 1.f ? " (missing)" : "", 100*car.floorDamage);
    if (ImGui::BeginTable("Tires", 9, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
        for (const char* label : {"Tire", "Surface C", "Core C", "Contact", "Wear", "Grain", "Blister", "Dirt", "Carcass"}) {
            ImGui::TableSetupColumn(label);
        }
        ImGui::TableHeadersRow();
        const char* names[] = {"FL", "FR", "RL", "RR"};
        for (size_t wheel = 0; wheel < car.tires.size(); ++wheel) {
            const TireState& tire = car.tires[wheel];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(names[wheel]);
            ImGui::TableNextColumn();
            temperature(tire.surfaceTemp);
            ImGui::TableNextColumn();
            temperature(tire.coreTemp);
            ImGui::TableNextColumn();
            const char* surface = tire.contact == TrackSurface::Asphalt ? "Asphalt"
                                : tire.contact == TrackSurface::Kerb ? "Kerb" : "Off-track";
            ImGui::TextUnformatted(surface);
            for (float value : {tire.wear, tire.graining, tire.blistering, tire.dirt}) {
                ImGui::TableNextColumn();
                ImGui::Text("%.0f%%", value * 100.0f);
            }
            ImGui::TableNextColumn();
            if (tire.carcassDamage >= 1.f) ImGui::TextColored(ImVec4(1,.32f,.2f,1), "PUNCTURE");
            else ImGui::Text("%.0f%%", tire.carcassDamage*100);
        }
        ImGui::EndTable();
    }
}

namespace {
constexpr double broadcastSamplePeriod = 0.1;
constexpr int broadcastSampleCount = 300;
constexpr ImU32 speedColor = IM_COL32(105, 187, 255, 255);
constexpr ImU32 throttleColor = IM_COL32(68, 229, 153, 255);
constexpr ImU32 brakeColor = IM_COL32(255, 102, 102, 255);
constexpr ImU32 gapColor = IM_COL32(197, 149, 255, 255);
constexpr ImGuiWindowFlags overlayFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

struct BroadcastSample {
    float speed = 0, throttle = 0, brake = 0;
    float gap = NO_TIME;
    int lapsBehind = 0;
};

std::array<BroadcastSample, broadcastSampleCount> broadcastSamples;
int broadcastHead = 0, broadcastCount = 0, broadcastDriver = -1;
double broadcastNextSample = 0;

ImU32 sectorResultColorU32(const SectorTiming& s, bool hasValue) {
    if (!hasValue || !std::isfinite(s.last)) return IM_COL32(54, 62, 76, 255);
    if (s.wasSessionBest) return IM_COL32(204, 122, 255, 255);
    if (s.wasPersonalBest) return IM_COL32(66, 230, 124, 255);
    return IM_COL32(255, 208, 72, 255);
}

void drawBroadcastMap(float width, float height) {
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height));
    if (splinePoints.size() < 2 || lapLength <= 0) return;
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(14, 18, 26, 210), 4.0f);
    draw->AddRect(origin, ImVec2(origin.x + width, origin.y + height), IM_COL32(52, 64, 82, 180), 4.0f);

    glm::vec2 low(splinePoints.front().x, splinePoints.front().z);
    glm::vec2 high = low;
    for (const auto& p : splinePoints) {
        low = glm::min(low, glm::vec2(p.x, p.z));
        high = glm::max(high, glm::vec2(p.x, p.z));
    }
    auto span = glm::max(high - low, glm::vec2(1));
    float scale = std::min((width - 28.f) / span.x, (height - 24.f) / span.y);
    auto point = [&](glm::vec3 p) {
        glm::vec2 offset = (glm::vec2(p.x, p.z) - (low + high) * 0.5f) * scale;
        return ImVec2(origin.x + width * 0.5f + offset.x, origin.y + height * 0.5f + offset.y);
    };

    const size_t n = splinePoints.size();
    // Dark outer casing for crisp silhouette contrast.
    for (size_t i = 0; i < n; ++i) {
        draw->AddLine(point(splinePoints[i]), point(splinePoints[(i + 1) % n]), IM_COL32(8, 10, 14, 235), 6.5f);
    }

    // Pit lane line between first and last team garage.
    draw->AddLine(point(pitStations.front()), point(pitStations.back()), IM_COL32(110, 122, 142, 200), 2.2f);

    // Sector-colored track surface + yellow flag pulse + DRS zone highlight.
    const bool yellowPulse = std::fmod(glfwGetTime() * 3.5, 1.0) < 0.65;
    constexpr ImU32 sectors[] = {IM_COL32(84, 154, 193, 255), IM_COL32(139, 158, 194, 255),
                                 IM_COL32(112, 174, 151, 255)};
    for (size_t i = 0; i < n; ++i) {
        const float frac = splineArc[i] / lapLength;
        const auto sector = sectorAt(frac);
        const bool inDrs = mainStraightDrs.start != mainStraightDrs.end &&
            (mainStraightDrs.start <= mainStraightDrs.end
                ? (frac >= mainStraightDrs.start && frac <= mainStraightDrs.end)
                : (frac >= mainStraightDrs.start || frac <= mainStraightDrs.end));
        ImU32 color = yellowHold[sector] > 0
            ? (yellowPulse ? IM_COL32(255, 210, 64, 255) : IM_COL32(175, 140, 38, 255))
            : (inDrs ? IM_COL32(52, 224, 172, 255) : sectors[sector]);
        draw->AddLine(point(splinePoints[i]), point(splinePoints[(i + 1) % n]), color, 3.2f);
    }

    // Sector boundary ticks (S1/S2) and perpendicular Start/Finish bar.
    auto drawTick = [&](float frac, ImU32 col, float halfLen, float thickness) {
        glm::vec3 tan(1, 0, 0);
        glm::vec3 pos = samplePath(frac * lapLength, tan);
        ImVec2 c = point(pos);
        glm::vec2 dir = glm::normalize(glm::vec2(tan.x, tan.z) + glm::vec2(1e-5f, 0.f));
        ImVec2 perp(-dir.y * halfLen, dir.x * halfLen);
        draw->AddLine(ImVec2(c.x - perp.x, c.y - perp.y), ImVec2(c.x + perp.x, c.y + perp.y), col, thickness);
    };
    drawTick(0.0f, IM_COL32_WHITE, 6.0f, 2.5f);
    drawTick(float(SECTOR_END_T[0]), IM_COL32(220, 228, 240, 210), 4.5f, 1.6f);
    drawTick(float(SECTOR_END_T[1]), IM_COL32(220, 228, 240, 210), 4.5f, 1.6f);

    // Safety car marker with pulsing amber ring.
    if (phase == SessionPhase::Racing &&
        (control.flag == ControlFlag::SafetyCar || control.flag == ControlFlag::Returning)) {
        auto p = point(glm::vec3(safetyCarPose()[3]));
        draw->AddCircleFilled(p, 4.5f, IM_COL32(255, 178, 40, 255));
        draw->AddCircle(p, yellowPulse ? 7.0f : 5.5f, IM_COL32(255, 210, 80, 220), 0, 1.4f);
        draw->AddText(ImVec2(p.x + 6.f, p.y - 6.f), IM_COL32(255, 210, 80, 255), "SC");
    }

    // Rival cars with dark outline + team color fill.
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (i == focusedCar || cars[i].retired || (phase == SessionPhase::Qualifying && !qualiActive[i])) continue;
        auto p = point(glm::vec3(cars[i].renderPose[3]));
        const auto color = TEAMS[cars[i].teamIndex].uiColor;
        ImU32 fill = ImGui::ColorConvertFloat4ToU32(ImVec4(color.r, color.g, color.b, isPitting(cars[i]) ? 0.55f : 1.0f));
        draw->AddCircleFilled(p, 3.6f, IM_COL32(10, 12, 16, 230));
        draw->AddCircleFilled(p, 2.7f, fill);
    }

    // Focused car: directional heading chevron + team core + white ring + driver code.
    const CarState& focusCar = cars[focusedCar];
    ImVec2 focus = point(glm::vec3(focusCar.renderPose[3]));
    glm::vec2 fwd(focusCar.renderPose[0][0], focusCar.renderPose[0][2]);
    float fwdLen = glm::length(fwd);
    if (fwdLen > 1e-4f) fwd /= fwdLen;
    else fwd = glm::vec2(1.f, 0.f);
    glm::vec2 right(-fwd.y, fwd.x);
    ImVec2 tip(focus.x + fwd.x * 8.5f, focus.y + fwd.y * 8.5f);
    ImVec2 leftWing(focus.x - fwd.x * 3.5f + right.x * 4.5f, focus.y - fwd.y * 3.5f + right.y * 4.5f);
    ImVec2 rightWing(focus.x - fwd.x * 3.5f - right.x * 4.5f, focus.y - fwd.y * 3.5f - right.y * 4.5f);
    const auto focusCol = TEAMS[focusCar.teamIndex].uiColor;
    draw->AddTriangleFilled(tip, leftWing, rightWing, IM_COL32_WHITE);
    draw->AddCircleFilled(focus, 4.5f, IM_COL32(16, 20, 28, 255));
    draw->AddCircleFilled(focus, 3.2f, ImGui::ColorConvertFloat4ToU32(ImVec4(focusCol.r, focusCol.g, focusCol.b, 1.f)));
    draw->AddCircle(focus, 4.8f, IM_COL32_WHITE, 0, 1.5f);
    draw->AddText(ImVec2(focus.x + 7.f, focus.y - 7.f), IM_COL32_WHITE, CAR_SETUPS[focusedCar].driverCode);

    // Compact S1 / S2 / S3 mini-sector status strip along bottom edge of map.
    const auto& secTimings = focusCar.timing.sectors;
    const float barY = origin.y + height - 6.0f;
    const float segW = (width - 20.f) / 3.0f;
    for (int s = 0; s < 3; ++s) {
        const bool activeThisLap = std::isfinite(secTimings[s].last) &&
            (raceTime - secTimings[s].crossedAt) < 120.0;
        const float x0 = origin.x + 8.f + s * (segW + 2.f);
        draw->AddRectFilled(ImVec2(x0, barY), ImVec2(x0 + segW, barY + 3.5f),
                            sectorResultColorU32(secTimings[s], activeThisLap), 1.5f);
    }
}

const BroadcastSample& broadcastSample(int i) {
    return broadcastSamples[(broadcastHead + broadcastSampleCount - broadcastCount + i) % broadcastSampleCount];
}

void drawBroadcastGraph(float width, float height, float range,
                        std::initializer_list<std::pair<float BroadcastSample::*, ImU32>> traces) {
    ImVec2 start = ImGui::GetCursorScreenPos();
    ImVec2 end(start.x+width, start.y+height);
    ImGui::Dummy(ImVec2(width,height));
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start,end,IM_COL32(16, 22, 33, 255),3);
    for (int i=1;i<6;++i) {
        float x = start.x + width*i/6;
        draw->AddLine(ImVec2(x,start.y),ImVec2(x,end.y),IM_COL32(44,55,72,255));
    }
    draw->AddLine(ImVec2(start.x,start.y+height*.5f),ImVec2(end.x,start.y+height*.5f),IM_COL32(44,55,72,255));
    for (const auto& [member, color] : traces) {
        ImVec2 prev;
        bool connected = false;
        for (int i=0;i<broadcastCount;++i) {
            float value = broadcastSample(i).*member;
            if (!std::isfinite(value)) {
                connected = false;
                continue;
            }
            float x = end.x - 1 - (width-2)*(broadcastCount-1-i)/(broadcastSampleCount-1);
            ImVec2 next(x,end.y-2-(height-4)*std::clamp(value/range,0.f,1.f));
            if (connected) draw->AddLine(prev,next,color,1.7f);
            prev = next;
            connected = true;
        }
    }
}

void renderSectorPopup(ImVec2 /*anchor*/) {
    const auto& timing = cars[focusedCar].timing;
    const auto& sectors = timing.sectors;
    auto latest = std::max_element(sectors.begin(), sectors.end(),
        [](const SectorTiming& a, const SectorTiming& b) { return a.crossedAt < b.crossedAt; });
    double elapsed = raceTime - latest->crossedAt;
    constexpr double duration = 4.5;
    if (elapsed < 0.0 || elapsed > duration || !std::isfinite(latest->last)) return;

    const float fadeIn = static_cast<float>(std::clamp(elapsed / 0.22, 0.0, 1.0));
    const float fadeOut = static_cast<float>(std::clamp((duration - elapsed) / 0.45, 0.0, 1.0));
    const float alpha = std::min(fadeIn, fadeOut);
    const int secIdx = static_cast<int>(latest - sectors.begin());
    const bool isLapFinish = secIdx == 2;

    const auto display = ImGui::GetIO().DisplaySize;
    const float yOffset = (1.0f - fadeIn) * -14.0f;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, 18.0f + yOffset), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.92f * alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 9.0f));

    if (ImGui::Begin("##SectorSplit", nullptr, overlayFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        const ImVec4 purple(0.82f, 0.50f, 1.0f, 1.0f);
        const ImVec4 green(0.28f, 0.92f, 0.52f, 1.0f);
        const ImVec4 yellow(1.0f, 0.82f, 0.28f, 1.0f);
        const ImVec4 accent = latest->wasSessionBest ? purple : (latest->wasPersonalBest ? green : yellow);
        const char* badge = latest->wasSessionBest ? "SESSION BEST"
                          : latest->wasPersonalBest ? "PERSONAL BEST" : "SECTOR SPLIT";

        // Left F1 broadcast color stripe.
        auto* draw = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        draw->AddRectFilled(wp, ImVec2(wp.x + 5.0f, wp.y + ws.y), ImGui::ColorConvertFloat4ToU32(accent), 3.0f);

        ImGui::Indent(4.0f);
        ImGui::TextColored(accent, "%s  ·  %s%s", CAR_SETUPS[focusedCar].driverCode,
                           isLapFinish ? "LAP COMPLETE (S3)" : (secIdx == 0 ? "SECTOR 1" : "SECTOR 2"),
                           "");
        ImGui::SameLine();
        ImGui::TextDisabled("|  %s", badge);

        ImGui::SetWindowFontScale(1.25f);
        ImGui::Text("%.3f s", latest->last);
        ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine();
        if (std::isfinite(latest->deltaToPreviousBest)) {
            ImGui::TextColored(latest->deltaToPreviousBest <= 0.0 ? accent : yellow,
                               "  %+.3f s vs PB", latest->deltaToPreviousBest);
        } else {
            ImGui::TextDisabled("  First timed split");
        }

        if (!latest->wasSessionBest && std::isfinite(sessionBestSectors[secIdx])) {
            const double gapToPurple = latest->last - sessionBestSectors[secIdx];
            if (gapToPurple > 0.0005) {
                ImGui::SameLine();
                ImGui::TextColored(purple, "  (%+.3f s vs Purple)", gapToPurple);
            }
        }

        // Three mini sector blocks showing full-lap progression.
        ImVec2 barPos = ImGui::GetCursorScreenPos();
        const float blockW = 68.0f;
        for (int s = 0; s < 3; ++s) {
            const bool valid = s <= secIdx && std::isfinite(sectors[s].last);
            const float x0 = barPos.x + s * (blockW + 6.0f);
            draw->AddRectFilled(ImVec2(x0, barPos.y + 2.0f), ImVec2(x0 + blockW, barPos.y + 7.0f),
                                sectorResultColorU32(sectors[s], valid), 2.0f);
        }
        ImGui::Dummy(ImVec2(blockW * 3.0f + 12.0f, 9.0f));
        ImGui::Unindent(4.0f);
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}
} // namespace

void resetBroadcastHistory() {
    broadcastHead = broadcastCount = 0;
    broadcastDriver = -1;
}

void sampleBroadcastHistory() {
    if (!carsMoving) return;
    if (broadcastDriver != focusedCar) {
        resetBroadcastHistory();
        broadcastDriver = focusedCar;
        broadcastNextSample = raceTime;
    }
    if (raceTime + 1e-8 < broadcastNextSample) return;
    broadcastNextSample += broadcastSamplePeriod;
    const auto& focus = cars[focusedCar];
    BroadcastSample sample{groundSpeed(focus)*3.6f, focus.audioThrottle, focus.brakeTelemetry};
    if (focus.manual && clutchHeld) sample.throttle = sample.brake = 0;
    if (phase == SessionPhase::Racing) {
        const auto& leader = cars[raceOrder().front()].timing;
        sample.lapsBehind = static_cast<int>(leader.raceProgress() - focus.timing.raceProgress());
        sample.gap = &leader == &focus.timing ? 0 : raceInterval(leader, focus.timing);
    }
    broadcastSamples[broadcastHead] = sample;
    broadcastHead = (broadcastHead+1) % broadcastSampleCount;
    broadcastCount = std::min(broadcastCount+1,broadcastSampleCount);
}

void renderBroadcastHud() {
    if (!showBroadcastHud || cameraTour || followView == FollowView::Free) return;
    auto display = ImGui::GetIO().DisplaySize;
    if (display.x < 260 || display.y < 240) return;
    float width = std::clamp(display.x*.32f, 180.f, 248.f);
    float mapHeight = std::min(140.f, display.y*.19f);
    float graphHeight = std::min(45.f, display.y*.067f);
    float bottom = display.y - (driveMode && display.x < 900 && display.y >= 470 ? 120.f : 12.f);
    ImGui::SetNextWindowPos(ImVec2(12,bottom), ImGuiCond_Always, ImVec2(0,1));
    ImGui::SetNextWindowBgAlpha(.91f);
    if (ImGui::Begin("##BroadcastHUD",nullptr,overlayFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s  /  TRACK MAP", CAR_SETUPS[focusedCar].driverCode);
        drawBroadcastMap(width,mapHeight);
        if (broadcastDriver == focusedCar && broadcastCount) {
            const auto& latest = broadcastSample(broadcastCount-1);
            if (phase == SessionPhase::Racing) {
                if (std::isfinite(latest.gap)) ImGui::Text("Leader gap  %.1f s",latest.gap);
                else if (latest.lapsBehind > 0) ImGui::Text("Leader gap  +%dL",latest.lapsBehind);
                else ImGui::TextUnformatted("Leader gap  --");
                float scale = 2;
                for (int i=0;i<broadcastCount;++i) {
                    float gap = broadcastSample(i).gap;
                    if (std::isfinite(gap)) scale = std::max(scale, gap);
                }
                ImGui::SameLine();
                ImGui::TextDisabled("0-%.0f s",std::ceil(scale));
                drawBroadcastGraph(width,graphHeight,std::ceil(scale),{{&BroadcastSample::gap,gapColor}});
            }
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(speedColor),"%.0f km/h",latest.speed);
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(throttleColor),"THR %.0f%%",latest.throttle*100);
            ImGui::SameLine();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(brakeColor),"BRK %.0f%%",latest.brake*100);
            drawBroadcastGraph(width,graphHeight,360,{{&BroadcastSample::speed,speedColor}});
            drawBroadcastGraph(width,graphHeight,1,{{&BroadcastSample::throttle,throttleColor},{&BroadcastSample::brake,brakeColor}});
            ImGui::TextDisabled("Past 30 s");
        }
    }
    ImVec2 panel = ImGui::GetWindowPos();
    ImGui::End();
    renderSectorPopup(ImVec2(panel.x, std::max(54.f, panel.y - 6.f)));
}

static void renderSetupControls(GarageSetup& setup, bool parcFerme) {
    if (parcFerme) {
        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.28f, 1.0f),
                           "PARC FERME: Aero/Tyres/Susp locked (Brake Bias & Diff live)");
    } else {
        ImGui::TextUnformatted("Presets");
        if (ImGui::Button("Monza Low Drag")) setup = presetGarageSetup(SetupPreset::MonzaLowDrag);
        ImGui::SameLine();
        if (ImGui::Button("Balanced")) setup = presetGarageSetup(SetupPreset::Balanced);
        ImGui::SameLine();
        if (ImGui::Button("High Downforce / Wet")) setup = presetGarageSetup(SetupPreset::HighDownforce);
    }

    ImGui::Spacing();
    ImGui::BeginDisabled(parcFerme);
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 1.0f), "Aerodynamics");
    ImGui::SliderFloat("Front Wing", &setup.frontWing, 1.0f, 50.0f, "%.0f / 50");
    ImGui::SliderFloat("Rear Wing", &setup.rearWing, 1.0f, 50.0f, "%.0f / 50");
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(1.0f, 0.50f, 0.42f, 1.0f), "Brakes (Live Steering Wheel)");
    ImGui::SliderFloat("Brake Bias (Front)", &setup.brakeBias, 50.0f, 66.0f, "%.1f%%");

    ImGui::Spacing();
    ImGui::BeginDisabled(parcFerme);
    ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.40f, 1.0f), "Tyre Pressures");
    ImGui::SliderFloat("Front PSI", &setup.frontTyrePsi, 21.0f, 25.0f, "%.1f psi");
    ImGui::SliderFloat("Rear PSI", &setup.rearTyrePsi, 19.5f, 23.5f, "%.1f psi");

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.52f, 0.94f, 0.66f, 1.0f), "Suspension");
    ImGui::SliderFloat("Stiffness", &setup.suspensionStiffness, 1.0f, 10.0f, "%.1f / 10");
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.84f, 0.64f, 1.0f, 1.0f), "Differential (Live Steering Wheel)");
    ImGui::SliderFloat("On-Throttle Diff", &setup.differentialLock, 50.0f, 100.0f, "%.0f%%");

    setup = clampGarageSetup(setup);

    float dragMult = setupDragMultiplier(setup);
    auto aeroGrip = setupAeroGripMultipliers(setup, 1.0f);
    BrakeSetupEffects brakeFx = setupBrakeEffects(setup);
    TyrePressureEffects fPsi = setupTyrePressureEffects(setup.frontTyrePsi, true);
    TyrePressureEffects rPsi = setupTyrePressureEffects(setup.rearTyrePsi, false);
    SuspensionEffects suspFx = setupSuspensionEffects(setup);
    DifferentialEffects diffFx = setupDifferentialEffects(setup);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.88f, 0.92f, 1.0f, 1.0f), "Engineering Estimate");
    ImGui::Text("Top Speed: %.0f km/h (DRS %.0f km/h) | Drag %.0f%%",
                estimatedTopSpeedKmh(setup, false), estimatedTopSpeedKmh(setup, true), dragMult * 100.0f);
    ImGui::Text("Aero Grip: Front %+.0f%% | Rear %+.0f%%",
                (aeroGrip[0] - 1.0f) * 100.0f, (aeroGrip[1] - 1.0f) * 100.0f);
    const char* biasNote = setup.brakeBias >= 59.0f ? "Front-heavy"
                         : setup.brakeBias <= 53.5f ? "Rear-loose"
                                                    : "Balanced";
    ImGui::Text("Braking: %s (Cap %.0f%% | Lock F %.0f%% / R %.0f%%)",
                biasNote, brakeFx.capacityMult * 100.0f, brakeFx.frontLockScale * 100.0f, brakeFx.rearLockScale * 100.0f);
    ImGui::Text("Tyres: Grip F %+.1f%% R %+.1f%% | Heat F %.0f%% R %.0f%%",
                (fPsi.gripMult - 1.0f) * 100.0f, (rPsi.gripMult - 1.0f) * 100.0f,
                fPsi.heatRateMult * 100.0f, rPsi.heatRateMult * 100.0f);
    ImGui::Text("Chassis: Turn-in %+.0f%% | Kerb %+.0f%% | Traction %+.0f%%",
                (suspFx.responseMult - 1.0f) * 100.0f, suspFx.kerbGripBonus * 100.0f,
                (diffFx.tractionMult - 1.0f) * 100.0f);
}

static void graphicsSettings() {
    static int level, percent, aniso;
    static Graphics::Scaling settings;
    static Graphics::Upscaler upscaler;
    static float sharpening;
    static bool resetEffects;
    if (ImGui::Button("Graphics...")) {
        level = Graphics::quality;
        percent = Graphics::manualScale;
        aniso = Graphics::anisotropy;
        settings = Graphics::scaling;
        upscaler = Graphics::upscaler;
        sharpening = Graphics::sharpening;
        resetEffects = false;
        ImGui::OpenPopup("Graphics settings");
    }
    if (!ImGui::BeginPopup("Graphics settings")) return;
    ImGui::TextColored(ImVec4(.31f,.92f,.77f,1), "GRAPHICS");
    ImGui::Separator();
    for (int i = 0; i < int(Graphics::presets.size()); ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::RadioButton(Graphics::presets[i].name, &level, i)) resetEffects = true;
    }
    const auto& preset = Graphics::presets[level];
    if (Graphics::custom() && !resetEffects) {
        ImGui::TextDisabled("Custom effects active. Pick a preset to reset.");
    } else {
        ImGui::Text("Shadows %d px   Rain %d%%", preset.shadowSize, preset.rainPercent);
        ImGui::TextDisabled("%s", level == 0 ? "Basic lighting, TAA and material detail" :
            level == 1 ? "Adds fog, bloom, SSAO and wet reflections" :
                         "Full reflections, light shafts and parallax");
    }
    ImGui::Spacing();
    ImGui::Checkbox("Automatic resolution scaling", &settings.automatic);
    if (settings.automatic) {
        ImGui::SetNextItemWidth(130);
        if (ImGui::BeginCombo("Target FPS", std::to_string(settings.target).c_str())) {
            for (int fps : Graphics::targets)
                if (ImGui::Selectable(std::to_string(fps).c_str(), settings.target == fps)) settings.target = fps;
            ImGui::EndCombo();
        }
        ImGui::SliderInt("Minimum", &settings.minimum, 50, settings.maximum, "%d%%", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderInt("Maximum", &settings.maximum, settings.minimum, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
    } else {
        ImGui::TextUnformatted("Render scale");
        ImGui::SetNextItemWidth(240);
        ImGui::SliderInt("##scale", &percent, 50, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine();
        if (ImGui::Button("Native")) percent = 100;
    }
    const int preview = settings.automatic ? std::clamp(Graphics::scale, settings.minimum, settings.maximum) : percent;
    ImGui::Text("Scene %d x %d   HUD %d x %d", Graphics::scaled(fbWidth, preview),
                Graphics::scaled(fbHeight, preview), fbWidth, fbHeight);
    ImGui::Spacing();
    int upscalerIdx = upscaler == Graphics::Upscaler::Temporal ? 1 : 0;
    ImGui::TextUnformatted("Upscaling");
    ImGui::RadioButton("Temporal Upscaling", &upscalerIdx, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Legacy TAA", &upscalerIdx, 0);
    upscaler = upscalerIdx == 1 ? Graphics::Upscaler::Temporal : Graphics::Upscaler::TAA;
    ImGui::SetNextItemWidth(240);
    ImGui::SliderFloat("CAS sharpening", &sharpening, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    const int anisoChoices[] = {1, 2, 4, 8, 16};
    const char* anisoLabel = aniso == 1 ? "Off (1x)" : aniso == 2 ? "2x" : aniso == 4 ? "4x" : aniso == 8 ? "8x" : "16x";
    ImGui::SetNextItemWidth(130);
    if (ImGui::BeginCombo("Anisotropic filtering", anisoLabel)) {
        for (int opt : anisoChoices) {
            if (opt > int(Graphics::maxAnisotropy()) && opt > 1) continue;
            const char* lbl = opt == 1 ? "Off (1x)" : opt == 2 ? "2x" : opt == 4 ? "4x" : opt == 8 ? "8x" : "16x";
            if (ImGui::Selectable(lbl, aniso == opt)) aniso = opt;
        }
        ImGui::EndCombo();
    }
    ImGui::Separator();
    if (ImGui::Button("Apply", ImVec2(145, 26))) {
        if (resetEffects) Graphics::apply(level, percent);
        Graphics::upscaler = upscaler;
        Graphics::sharpening = std::clamp(sharpening, 0.0f, 1.0f);
        if (Graphics::anisotropy != aniso) {
            Graphics::anisotropy = aniso;
            Graphics::refreshAnisotropy();
        }
        Graphics::configure(settings, percent);
        Graphics::saveSettings();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(145, 26))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void renderUI() {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.86f);
    ImGui::Begin("Race Control", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

    ImGui::Text("FPS: %.1f | Frame: %.2f ms", io.Framerate, 1000.0f / std::max(io.Framerate, 0.001f));
    ImGui::SameLine();
    graphicsSettings();
    const CarState& focusHudCar = cars[focusedCar];
    char gearBuf[16];
    if (focusHudCar.gear < 0) std::snprintf(gearBuf, sizeof(gearBuf), "R");
    else if (focusHudCar.gear == 0) std::snprintf(gearBuf, sizeof(gearBuf), "N");
    else std::snprintf(gearBuf, sizeof(gearBuf), "%d", focusHudCar.gear);
    ImGui::Text("Mode: %s | %.0f km/h | Gear %s | %.0f RPM",
                currentModeLabel(), std::abs(focusHudCar.speed) * 3.6f, gearBuf, focusHudCar.rpm);
    float focusLapsLeft = focusHudCar.fuelKg / carFuelPerLap(focusHudCar);
    if (phase == SessionPhase::Racing) {
        float margin = fuelLapsMargin(focusHudCar);
        ImGui::Text("Fuel: %.1f kg (%.1f L | %+.1f margin) | Mass: %.0f kg",
                    focusHudCar.fuelKg, focusLapsLeft, margin, DRY_CAR_MASS_KG + focusHudCar.fuelKg);
    } else {
        ImGui::Text("Fuel: %.1f kg (%.1f laps) | Mass: %.0f kg",
                    focusHudCar.fuelKg, focusLapsLeft, DRY_CAR_MASS_KG + focusHudCar.fuelKg);
    }
    ImGui::TextUnformatted("Engine:");
    for (int m = 0; m < ENGINE_MODE_COUNT; ++m) {
        ImGui::SameLine();
        EngineMode modeVal = static_cast<EngineMode>(m);
        bool activeMode = focusHudCar.engineMode == modeVal;
        if (activeMode) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.52f, 0.34f, 1.0f));
        char btnLabel[32];
        std::snprintf(btnLabel, sizeof(btnLabel), "%s [%d]", ENGINE_MODES[m].shortName, 7 + m);
        if (ImGui::SmallButton(btnLabel)) cars[focusedCar].engineMode = modeVal;
        if (activeMode) ImGui::PopStyleColor();
    }
    ImGui::Checkbox("Live Timing (J)", &showLiveTiming);
    ImGui::Checkbox("Broadcast HUD", &showBroadcastHud);
    if (ImGui::CollapsingHeader("Weather Director / Forecast")) renderWeatherPanel();
    if (ImGui::CollapsingHeader("Pit strategy")) renderPitStrategy(false);
    if (ImGui::CollapsingHeader("Audio")) {
        if (!audioReady) ImGui::TextUnformatted("Playback device unavailable");
        if (ImGui::Button(audioMix.muted ? "Unmute (N)" : "Mute (N)")) audioMix.muted = !audioMix.muted;
        ImGui::SliderFloat("Master Volume", &audioMix.master, 0, 1);
        ImGui::SliderFloat("Engine", &audioMix.engine, 0, 1);
        ImGui::SliderFloat("Tires / Environment", &audioMix.environment, 0, 1);
        ImGui::SliderFloat("Effects", &audioMix.effects, 0, 1);
    }
    if (ImGui::CollapsingHeader("Team Radio")) {
        ImGui::Checkbox("Radio tones", &radioChannel.tones);
        ImGui::SameLine();
        ImGui::Checkbox("Local speech (Linux)", &radioChannel.speech);
        if (ImGui::Button("Request race report (I)")) requestRadioReport();
        for (const auto& text : radioChannel.history) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 370.0f);
            ImGui::TextUnformatted(text.c_str());
            ImGui::PopTextWrapPos();
        }
    }
    if (ImGui::CollapsingHeader("Controller / Wheel")) {
        int inSrc = static_cast<int>(gamepad.source);
        ImGui::TextUnformatted("Control Source");
        if (ImGui::Combo("##InputSourcePanel", &inSrc, "Auto (Keyboard + Gamepad)\0Keyboard Only\0Gamepad / Wheel Only\0")) {
            gamepad.source = static_cast<GamepadState::InputSource>(inSrc);
        }
        if (gamepad.connected) {
            if (gamepad.useGamepad()) {
                ImGui::TextColored(ImVec4(0.32f, 0.92f, 0.62f, 1.0f), "%s (%s)",
                                   gamepad.name.c_str(), gamepad.isGamepad ? "Gamepad" : "Wheel/Joystick");
                ImGui::Text("Steer %+.2f  |  Thr %.0f%%  |  Brk %.0f%%",
                            gamepad.steer, gamepad.throttle * 100.f, gamepad.brake * 100.f);
            } else {
                ImGui::TextColored(ImVec4(0.88f, 0.72f, 0.30f, 1.0f), "%s (Muted - Keyboard Only)",
                                   gamepad.name.c_str());
            }
        } else {
            ImGui::TextDisabled("No controller or steering wheel detected");
        }
        ImGui::BeginDisabled(!gamepad.useGamepad());
        ImGui::SliderFloat("Steering deadzone", &gamepad.deadzone, 0.0f, 0.25f, "%.2f");
        ImGui::SliderFloat("Steering curve", &gamepad.linearity, 1.0f, 2.5f, "%.2f");
        ImGui::Checkbox("Invert pedals", &gamepad.invertPedals);
        ImGui::Checkbox("Controller rumble", &gamepad.rumbleEnabled);
        if (gamepad.rumbleEnabled) {
            ImGui::SliderFloat("Rumble strength", &gamepad.rumbleStrength, 0.0f, 1.0f, "%.2f");
            if (gamepad.connected) {
                ImGui::TextDisabled("Motors: Low %.0f%% | High %.0f%%",
                                    gamepad.rumbleLow * 100.f, gamepad.rumbleHigh * 100.f);
            }
        }
        ImGui::EndDisabled();

        ImGui::Separator();
        ImGui::TextUnformatted("Key & Controller Bindings");
        if (gamepad.captureAction >= 0) {
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.28f, 1.0f),
                               gamepad.captureIsGamepad
                                   ? "Press a controller button for %s (Esc to cancel)..."
                                   : "Press a key for %s (Esc to cancel)...",
                               InputBindings::actionName(static_cast<InputAction>(gamepad.captureAction)));
        }
        if (ImGui::BeginTable("InputRemapTable", 3,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.15f);
            ImGui::TableSetupColumn("Keyboard", ImGuiTableColumnFlags_WidthFixed, 92.0f);
            ImGui::TableSetupColumn("Gamepad", ImGuiTableColumnFlags_WidthFixed, 106.0f);
            ImGui::TableHeadersRow();
            for (int i = 0; i < static_cast<int>(InputBindings::ACTION_COUNT); ++i) {
                InputAction action = static_cast<InputAction>(i);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(InputBindings::actionName(action));

                ImGui::TableSetColumnIndex(1);
                if (gamepad.bindings.keyRebindable(action)) {
                    bool capKb = (gamepad.captureAction == i && !gamepad.captureIsGamepad);
                    char kbLabel[48];
                    std::snprintf(kbLabel, sizeof(kbLabel), "%s##kb%d",
                                  capKb ? "..." : InputBindings::keyName(gamepad.bindings.key(action)), i);
                    if (ImGui::Button(kbLabel, ImVec2(-1.0f, 0.0f))) {
                        gamepad.captureAction = capKb ? -1 : i;
                        gamepad.captureIsGamepad = false;
                    }
                } else {
                    ImGui::TextDisabled("Esc");
                }

                ImGui::TableSetColumnIndex(2);
                if (gamepad.bindings.buttonRebindable(action)) {
                    bool capGp = (gamepad.captureAction == i && gamepad.captureIsGamepad);
                    char gpLabel[48];
                    std::snprintf(gpLabel, sizeof(gpLabel), "%s##gp%d",
                                  capGp ? "..." : InputBindings::gamepadButtonName(gamepad.bindings.button(action)), i);
                    if (ImGui::Button(gpLabel, ImVec2(-1.0f, 0.0f))) {
                        gamepad.captureAction = capGp ? -1 : i;
                        gamepad.captureIsGamepad = true;
                    }
                } else {
                    ImGui::TextDisabled("Analog");
                }
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Reset Default Bindings")) {
            gamepad.bindings.resetDefaults();
            gamepad.captureAction = -1;
        }
    }
    if (ImGui::CollapsingHeader("Lap Records & Leaderboard")) {
        const auto& catalog = circuitCatalog();
        static int recCircuit = -1;
        if (recCircuit < 0 || recCircuit >= static_cast<int>(catalog.size())) recCircuit = selectedCircuit;
        if (ImGui::BeginCombo("Circuit##Records", catalog[recCircuit].name.c_str())) {
            for (int c = 0; c < static_cast<int>(catalog.size()); ++c) {
                if (ImGui::Selectable(catalog[c].name.c_str(), c == recCircuit)) recCircuit = c;
            }
            ImGui::EndCombo();
        }
        const std::string& recName = catalog[recCircuit].name;
        int bestComp = -1;
        LapRecord bestAll = personalRecords.overallBest(recName, &bestComp);
        if (std::isfinite(bestAll.lapTime)) {
            ImGui::TextColored(ImVec4(0.84f, 0.54f, 1.0f, 1.0f), "Track Record: %s (%s | %s)",
                               formatLapTime(bestAll.lapTime).c_str(),
                               TIRE_COMPOUNDS[std::clamp(bestComp, 0, 4)].name,
                               bestAll.driver.empty() ? "--" : bestAll.driver.c_str());
        } else {
            ImGui::TextDisabled("No recorded flying laps yet for %s", recName.c_str());
        }
        if (ImGui::BeginTable("PersonalRecordsTable", 6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Compound", ImGuiTableColumnFlags_WidthStretch, 1.25f);
            ImGui::TableSetupColumn("Best Lap", ImGuiTableColumnFlags_WidthFixed, 72.0f);
            ImGui::TableSetupColumn("S1", ImGuiTableColumnFlags_WidthFixed, 54.0f);
            ImGui::TableSetupColumn("S2", ImGuiTableColumnFlags_WidthFixed, 54.0f);
            ImGui::TableSetupColumn("S3", ImGuiTableColumnFlags_WidthFixed, 54.0f);
            ImGui::TableSetupColumn("Cond", ImGuiTableColumnFlags_WidthFixed, 38.0f);
            ImGui::TableHeadersRow();
            auto it = personalRecords.circuits.find(recName);
            for (int c = 0; c < 5; ++c) {
                const auto& comp = TIRE_COMPOUNDS[c];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(ImVec4(comp.color.r, comp.color.g, comp.color.b, 1.0f), "%s", comp.name);
                if (it != personalRecords.circuits.end() && std::isfinite(it->second[c].lapTime)) {
                    const LapRecord& r = it->second[c];
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(formatLapTime(r.lapTime).c_str());
                    for (int s = 0; s < 3; ++s) {
                        ImGui::TableSetColumnIndex(2 + s);
                        if (std::isfinite(r.sectors[s])) ImGui::Text("%.2f", r.sectors[s]);
                        else ImGui::TextDisabled("--");
                    }
                    ImGui::TableSetColumnIndex(5);
                    ImGui::TextUnformatted(r.wet ? "Wet" : "Dry");
                } else {
                    for (int col = 1; col <= 5; ++col) {
                        ImGui::TableSetColumnIndex(col);
                        ImGui::TextDisabled("--");
                    }
                }
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Clear All Lap Records")) {
            personalRecords.clear();
        }
    }
    if (ImGui::CollapsingHeader("Driving assists")) {
        ImGui::Checkbox("ABS", &absEnabled);
        int mode = static_cast<int>(tractionControl);
        ImGui::SetNextItemWidth(100.0f);
        if (ImGui::Combo("Traction Control", &mode, "Off\0Medium\0Full\0")) {
            tractionControl = static_cast<TractionControl>(mode);
        }
        int gMode = static_cast<int>(gearboxMode);
        ImGui::SetNextItemWidth(120.0f);
        if (ImGui::Combo("Gearbox", &gMode, "Automatic\0Manual (Up/Down)\0")) {
            gearboxMode = static_cast<GearboxMode>(gMode);
        }
        int pMode = static_cast<int>(pitAssistMode);
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::Combo("Pit Stop Control", &pMode, "Assisted (Auto Slow & Steer)\0Manual (M Limiter)\0")) {
            pitAssistMode = static_cast<PitAssistMode>(pMode);
        }
        int dMode = static_cast<int>(damageMode);
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::Combo("Damage Realism", &dMode, "None\0Low\0Medium\0Ultra-Realistic\0")) {
            damageMode = static_cast<DamageMode>(dMode);
        }
        int tlMode = static_cast<int>(trackLimitsMode);
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::Combo("Track Limits", &tlMode, "None\0Softened (3x lenient)\0Ultra-Realistic\0")) {
            trackLimitsMode = static_cast<TrackLimitsMode>(tlMode);
        }
        ImGui::Checkbox("Dynamic Racing Line", &showRacingLine);
        ImGui::Checkbox("Show Ghost Cars (Qualifying)", &showGhostCars);
    }
    if (ImGui::CollapsingHeader("Tire telemetry")) renderTireTelemetry(cars[focusedCar]);
    if (phase==SessionPhase::Racing && ImGui::CollapsingHeader("Race director")) {
        if (ImGui::Button("Deploy VSC") && control.flag==ControlFlag::Green) setControlFlag(ControlFlag::VSC);
        ImGui::SameLine();
        if (ImGui::Button("Deploy SC") && (control.flag==ControlFlag::Green || control.flag==ControlFlag::VSC))
            setControlFlag(ControlFlag::SafetyCar);
        if (ImGui::Button("Suspend race")) setControlFlag(ControlFlag::Red);
        ImGui::SameLine();
        if (ImGui::Button("End caution")) {
            if (control.flag==ControlFlag::SafetyCar) setControlFlag(ControlFlag::Returning);
            if (control.flag==ControlFlag::VSC) setControlFlag(ControlFlag::Green);
        }
    }
    if (ImGui::CollapsingHeader("Race controls")) {
        ImGui::TextUnformatted("V  Cycle Chase / Cockpit / T-Cam (C to leave Drive)");
        ImGui::TextUnformatted("Left / Right arrow  Hold to glance onboard");
        ImGui::TextUnformatted("Drive Mode");
        ImGui::BulletText("Q  Toggle DRS when available");
        ImGui::BulletText("Left Alt  Hold with throttle for ERS");
        ImGui::BulletText("7 / 8 / 9  Engine Mode: Save / Normal / Push (F5 cycle)");
        ImGui::BulletText("Up / Down (or . / ,)  Shift gears (Manual / Override)");
        ImGui::BulletText("M  Toggle 80 km/h pit limiter (Manual Pit Mode)");
        ImGui::BulletText("S  Brake and recharge ERS");
        ImGui::TextUnformatted("J  Toggle Live Timing in Drive or Chase");
        ImGui::TextUnformatted("U  Next pit tyres | Y  Box / Accept call | 6  Refuse call | I  Radio");
        ImGui::TextUnformatted("F3  Fast-forward limp to pits (8x) when car is damaged");
    }
    ImGui::Separator();

    ImGui::TextUnformatted("Render Mode");
    if (ImGui::RadioButton("Solid", polygonMode == GL_FILL)) {
        polygonMode = GL_FILL;
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Wireframe", polygonMode == GL_LINE)) {
        polygonMode = GL_LINE;
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Point", polygonMode == GL_POINT)) {
        polygonMode = GL_POINT;
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
        glPointSize(3.0f);
    }
    ImGui::Checkbox("Flat shading", &flatShading);
    ImGui::Separator();

    ImGui::TextUnformatted("Lighting & Atmosphere");
    ImGui::Checkbox("Moon (directional)", &moonEnabled);
    ImGui::Checkbox("Floodlights (point)", &floodlightsEnabled);
    ImGui::Checkbox("Track lights (120)", &trackLightsEnabled);
    ImGui::Checkbox("Performance overlay (F6)", &Performance::overlay);
    ImGui::Checkbox("Frustum culling", &frustumCullingEnabled);
    ImGui::Checkbox("Occlusion culling", &occlusionCullingEnabled);
    ImGui::Checkbox("Opaque Z-prepass", &zPrepassEnabled);
    ImGui::Text("Occlusion tests (main view): %u", mainViewStats.occlusionTests);
    ImGui::Text("Mesh triangles submitted (main view): %u / %u", mainViewStats.submittedTriangles, mainViewStats.totalTriangles);
    ImGui::Checkbox("Level of detail", &lodEnabled);
    if (lodEnabled) ImGui::Checkbox("Smooth LOD transitions", &smoothLod);
    ImGui::Text("Pines drawn: %d / %d", visiblePineCount, (int)pineInstances.size());
    if (visiblePineCount)
        ImGui::Text("Pines high / medium / low: %d / %d / %d",
                    pineLodCounts[0], pineLodCounts[1], pineLodCounts[2]);
    ImGui::Checkbox("Car spotlight", &spotlightsEnabled);
    ImGui::Text("Rain %.0f%% | Track water %.0f%%", weather.rain * 100, trackWetness * 100);
    ImGui::Checkbox("Volumetric fog", &fogEnabled);
    ImGui::SliderFloat("Fog density", &fogDensity, 0.0f, 0.01f, "%.4f");
    ImGui::SliderFloat("Height falloff", &fogFalloff, 0.0f, 0.15f, "%.3f");
    ImGui::SliderFloat("Fog variation", &fogVariation, 0.0f, 1.0f, "%.2f");
    ImGui::Checkbox("Light shafts", &lightShaftsEnabled);
    ImGui::SliderFloat("Shaft strength", &lightShaftStrength, 0.0f, 3.0f, "%.2f");
    ImGui::Checkbox("Auto-exposure (eye adaptation)", &autoExposureEnabled);
    ImGui::SliderFloat(autoExposureEnabled ? "Exposure compensation" : "Exposure", &exposure, 0.2f, 4.0f, "%.2f");
    ImGui::Checkbox("Bloom", &bloomEnabled);
    ImGui::SliderFloat("Bloom strength", &bloomStrength, 0.0f, 3.0f, "%.2f");
    ImGui::SliderFloat("Sky time", &skyTime, 0.0f, 24.0f, "%.2f h");
    ImGui::Checkbox("Animate sky", &skyAnimated);
    ImGui::Separator();

    ImGui::TextUnformatted("Post FX");
    ImGui::Checkbox("SSR", &ssrEnabled);
    ImGui::Checkbox("Planar reflections (wet track)", &planarReflectionsEnabled);
    ImGui::SliderFloat("Reflection strength", &planarReflectionStrength, 0.0f, 1.0f, "%.2f");
    ImGui::Checkbox("Ambient occlusion (SSAO)", &ssaoEnabled);
    ImGui::SliderFloat("AO strength", &ssaoStrength, 0.0f, 2.0f, "%.2f");
    ImGui::Checkbox("TAA / Temporal upscaling", &taaEnabled);
    if (taaEnabled) {
        bool temporal = Graphics::upscaler == Graphics::Upscaler::Temporal;
        if (ImGui::Checkbox("Native temporal upscaling", &temporal))
            Graphics::upscaler = temporal ? Graphics::Upscaler::Temporal : Graphics::Upscaler::TAA;
    }
    ImGui::SliderFloat("CAS sharpening", &Graphics::sharpening, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Motion blur", &motionBlurStrength, 0.0f, 1.0f, "%.2f");
    ImGui::Checkbox("Parallax", &parallaxEnabled);
    ImGui::Checkbox("Normal mapping", &normalMappingEnabled);
    ImGui::Checkbox("Roughness mapping", &roughnessMappingEnabled);
    ImGui::Checkbox("Clear coat", &clearCoatEnabled);
    ImGui::SliderFloat("Coat strength", &clearCoatStrength, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Coat roughness", &clearCoatRoughness, 0.12f, 0.5f, "%.2f");
    ImGui::Separator();

    ImGui::TextUnformatted("Driving & Pit Stop");
    CarState& focus = cars[focusedCar];
    const auto& focusDriver = CAR_SETUPS[focusedCar];
    const TeamInfo& focusTeam = TEAMS[focus.teamIndex];
    ImGui::Text("Wetness: %.0f%% | #%d %s (%s)", trackWetness * 100.0f,
                focusDriver.driverNumber, focusDriver.driverName, focusTeam.name);
    ImGui::BeginDisabled(driveMode);
    char currentCarLabel[96];
    std::snprintf(currentCarLabel, sizeof(currentCarLabel), "#%d %s - %s (Box %d)",
                  focusDriver.driverNumber, focusDriver.driverName, focusTeam.name, focus.pitStation + 1);
    if (ImGui::BeginCombo("Driver (B)", currentCarLabel)) {
        for (int i = 0; i < CAR_COUNT; ++i) {
            const auto& d = CAR_SETUPS[i];
            char itemLabel[96];
            std::snprintf(itemLabel, sizeof(itemLabel), "#%d %s - %s (Box %d)",
                          d.driverNumber, d.driverName, TEAMS[d.teamIndex].name, cars[i].pitStation + 1);
            bool selected = (i == focusedCar);
            if (ImGui::Selectable(itemLabel, selected) && !selected) {
                focusedCar = i;
                radioChannel.changeDriver();
                if (followView == FollowView::Chase) snapChaseCamera();
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    int diffIdx = static_cast<int>(aiDifficulty);
    if (ImGui::Combo("AI Difficulty", &diffIdx, "Rookie\0Amateur\0Professional\0Legend\0")) {
        applyAiDifficulty(static_cast<AiDifficulty>(diffIdx));
    }
    ImGui::SliderFloat("AI Pace", &aiPace, 0.75f, 1.30f, "%.2fx");
    glm::vec3 focusPos(focus.renderPose[3]);
    const TireCompoundInfo& currentTire = TIRE_COMPOUNDS[focus.tireCompound];
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Tires: %s (%.0f%% worn)", currentTire.name, 100.0f * averageTireWear(focus));
    ImGui::SameLine();
    ImGui::ColorButton("##tireColor", ImVec4(currentTire.color.r, currentTire.color.g, currentTire.color.b, 1.0f),
                       ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(18, 18));
    ImGui::SameLine();
    ImGui::Text("| Next: %s", TIRE_COMPOUNDS[focus.nextTireCompound].name);

    const char* pitStatus = "ON TRACK";
    ImVec4 statusColor(0.75f, 0.82f, 0.90f, 1.0f);
    if (focus.pitStopActive) {
        pitStatus = "SERVICING IN PIT BOX (Changing Tires...)";
        statusColor = ImVec4(1.0f, 0.72f, 0.15f, 1.0f);
    } else if (focus.pitRoute == PitRoute::Entering) {
        pitStatus = "AI ENTERING PIT LANE";
    } else if (focus.pitRoute == PitRoute::Leaving) {
        pitStatus = "AI REJOINING TRACK";
    } else if (focus.pitStopCooldown > 3.2f) {
        pitStatus = "PIT STOP COMPLETE - GO! GO!";
        statusColor = ImVec4(0.25f, 1.0f, 0.45f, 1.0f);
    } else if (isInsidePitBox(focusPos, focus.pitStation)) {
        pitStatus = "IN PIT BOX (Slow down < 7.5 m/s or press E)";
        statusColor = ImVec4(0.30f, 1.0f, 0.65f, 1.0f);
    } else if (isInsidePitLane(focusPos)) {
        pitStatus = "IN PIT LANE (Enter Team Box or press E)";
        statusColor = ImVec4(0.35f, 0.90f, 1.0f, 1.0f);
    }
    ImGui::TextColored(statusColor, "Team Garage %d of %d (%s) | %s",
                       focus.pitStation + 1, TEAM_COUNT, focusTeam.name, pitStatus);

    float pitProgress = focus.pitStopActive
        ? glm::clamp(focus.pitStopTimer / focus.pitServiceDuration, 0.0f, 1.0f)
        : (focus.pitStopCooldown > 3.2f ? 1.0f : 0.0f);
    char progBuf[64];
    if (focus.pitStopActive) {
        std::snprintf(progBuf, sizeof(progBuf), "Pit Stop: %.1fs / %.1fs (%.0f%%)",
                      focus.pitStopTimer, focus.pitServiceDuration, pitProgress * 100.0f);
    } else {
        std::snprintf(progBuf, sizeof(progBuf), "Pit Stops: %d | Ready", focus.pitStopsCompleted);
    }
    ImGui::ProgressBar(pitProgress, ImVec2(260.0f, 0.0f), progBuf);

    bool allowPracticePitShortcuts = (phase == SessionPhase::Practice);
    ImGui::BeginDisabled(!allowPracticePitShortcuts);
    if (ImGui::Button("Send Car to Pit Box (G)")) {
        startPitStop(focusedCar, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset Pit")) {
        resetPitState(focusedCar);
    }
    ImGui::EndDisabled();
    if (!allowPracticePitShortcuts) {
        ImGui::TextDisabled("Practice-only shortcuts disabled during Race / Qualifying");
    }
    ImGui::Separator();

    if (ImGui::CollapsingHeader("Car Setup (Garage)")) {
        bool parcFerme = (phase == SessionPhase::Racing || phase == SessionPhase::Qualifying || phase == SessionPhase::Grid);
        renderSetupControls(focus.setup, parcFerme);
        if (focusedCar == selectedDriver) {
            playerSetup = focus.setup;
        }
    }
    ImGui::Separator();

    ImGui::TextUnformatted("Animations & Camera");
    if (ImGui::Button(carsMoving ? "Pause Animations" : "Resume Animations")) carsMoving = !carsMoving;
    ImGui::SameLine();
    if (ImGui::Button("Reset Car")) resetFocusedCar();
    if (ImGui::Button("Next camera (V)")) cycleFollowView();
    ImGui::SameLine();
    if (phase == SessionPhase::Practice && ImGui::Button(cameraTour ? "Stop Presentation Tour" : "Presentation Tour")) toggleCameraTour();
    ImGui::BeginDisabled(!Replay::canStart());
    if (ImGui::Button("Instant Replay (F4)")) Replay::start();
    ImGui::EndDisabled();
    const char* restartBtn = phase == SessionPhase::Qualifying ? "Restart Qualifying"
                           : phase == SessionPhase::Practice   ? "Restart Practice"
                                                               : "Restart Race";
    if (ImGui::Button(restartBtn)) {
        restartCurrentSession();
    }
    if ((phase == SessionPhase::Racing || phase == SessionPhase::Qualifying || phase == SessionPhase::Grid) && !focus.retired) {
        ImGui::SameLine();
        if (ImGui::Button("Retire Car (DNF)")) {
            retireCar(focusedCar, "Retired");
        }
    }
    if (ImGui::Button("Return to Starting Menu (F2)")) {
        enterMenu();
    }

    ImGui::End();
}

void renderPowertrainHud() {
    if (!driveMode || cameraTour) return;
    if (phase != SessionPhase::Qualifying && phase != SessionPhase::Racing && phase != SessionPhase::Practice) return;
    if (clutchHeld) return;

    const CarState& car = cars[focusedCar];
    const auto size = ImGui::GetIO().DisplaySize;
    const float dashW = 340.0f;
    ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, size.y - 12.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::SetNextWindowSize(ImVec2(dashW, 0.0f));
    ImGui::Begin("##PowertrainDash", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);

    auto* draw = ImGui::GetWindowDrawList();
    ImVec2 ledPos = ImGui::GetCursorScreenPos();
    float barW = dashW - 16.0f;
    const int ledCount = 15;
    float ledGap = 3.5f;
    float ledW = (barW - ledGap * (ledCount - 1)) / ledCount;
    float shiftFrac = shiftLightsFraction(car.rpm);
    bool flashShift = shiftFrac >= 1.0f && car.gear >= 1 && car.gear < GEAR_COUNT &&
                      std::fmod(glfwGetTime() * 14.0, 1.0) < 0.5;
    for (int k = 0; k < ledCount; ++k) {
        float thresh = static_cast<float>(k + 1) / ledCount;
        bool on = flashShift || shiftFrac >= thresh - 0.03f;
        ImU32 col;
        if (flashShift) {
            col = IM_COL32(130, 210, 255, 255);
        } else if (k < 5) {
            col = on ? IM_COL32(42, 232, 92, 255) : IM_COL32(24, 44, 30, 255);
        } else if (k < 10) {
            col = on ? IM_COL32(246, 56, 42, 255) : IM_COL32(52, 26, 26, 255);
        } else {
            col = on ? IM_COL32(64, 158, 255, 255) : IM_COL32(24, 36, 54, 255);
        }
        float x0 = ledPos.x + k * (ledW + ledGap);
        draw->AddRectFilled(ImVec2(x0, ledPos.y), ImVec2(x0 + ledW, ledPos.y + 9.0f), col, 2.0f);
    }
    ImGui::Dummy(ImVec2(barW, 12.0f));

    char gearText[16];
    if (car.gear < 0) std::snprintf(gearText, sizeof(gearText), "R");
    else if (car.gear == 0) std::snprintf(gearText, sizeof(gearText), "N");
    else std::snprintf(gearText, sizeof(gearText), "%d", car.gear);

    ImVec4 gearCol = flashShift ? ImVec4(0.45f, 0.86f, 1.0f, 1.0f)
                   : car.gear == 0 ? ImVec4(1.0f, 0.82f, 0.25f, 1.0f)
                   : car.gear < 0 ? ImVec4(1.0f, 0.36f, 0.30f, 1.0f)
                   : ImVec4(1.0f, 1.0f, 1.0f, 1.0f);

    float kmh = std::abs(car.speed) * 3.6f;
    ImGui::SetWindowFontScale(1.45f);
    ImGui::TextColored(gearCol, "G:%s", gearText);
    ImGui::SameLine(72.0f);
    ImGui::Text("%3.0f km/h", kmh);
    ImGui::SetWindowFontScale(1.0f);
    ImGui::SameLine(196.0f);
    ImGui::Text("%5.0f RPM", car.rpm);

    float lapsFuel = car.fuelKg / carFuelPerLap(car);
    float margin = phase == SessionPhase::Racing ? fuelLapsMargin(car) : 0.0f;
    ImVec4 fuelCol = car.fuelKg <= 0.01f ? ImVec4(1.0f, 0.24f, 0.20f, 1.0f)
                   : (phase == SessionPhase::Racing ? margin < -0.1f : lapsFuel < 1.0f) ? ImVec4(1.0f, 0.36f, 0.26f, 1.0f)
                   : (phase == SessionPhase::Racing ? margin < 0.3f : lapsFuel < 2.5f)  ? ImVec4(1.0f, 0.80f, 0.24f, 1.0f)
                                                                                      : ImVec4(0.42f, 0.90f, 0.58f, 1.0f);
    if (car.fuelKg <= 0.01f) {
        ImGui::TextColored(fuelCol, "FUEL EMPTY");
    } else if (phase == SessionPhase::Racing) {
        ImGui::TextColored(fuelCol, "FUEL %.1fkg (%+.1fL)", car.fuelKg, margin);
    } else {
        ImGui::TextColored(fuelCol, "FUEL %.1f kg (%.1f L)", car.fuelKg, lapsFuel);
    }
    ImGui::SameLine();
    const EngineModeInfo& modeInf = engineModeInfo(car.engineMode);
    ImVec4 modeCol = car.engineMode == EngineMode::Save ? ImVec4(0.35f, 0.88f, 1.0f, 1.0f)
                   : car.engineMode == EngineMode::Push ? ImVec4(1.0f, 0.52f, 0.24f, 1.0f)
                                                        : ImVec4(0.78f, 0.84f, 0.90f, 1.0f);
    ImGui::TextColored(modeCol, "| %s", modeInf.shortName);
    ImGui::SameLine();
    ImGui::TextDisabled("| ERS %.0f%% | %s | ESC", car.rules.battery * 100.0f,
                        gearboxMode == GearboxMode::Manual ? "MAN" : "AUTO");

    // Throttle (green) & Brake (red) pedal bars
    ImVec2 pPos = ImGui::GetCursorScreenPos();
    float halfW = (barW - 8.0f) * 0.5f;
    float thr = std::max(gamepad.isKeyDown(InputAction::Throttle) ? 1.0f : 0.0f,
                         gamepad.useGamepad() ? gamepad.throttle : 0.0f);
    float brk = car.speed > 0.3f
        ? std::max(gamepad.isKeyDown(InputAction::Brake) ? 1.0f : 0.0f,
                   gamepad.useGamepad() ? gamepad.brake : 0.0f)
        : 0.0f;
    draw->AddRectFilled(pPos, ImVec2(pPos.x + halfW, pPos.y + 6.0f), IM_COL32(28, 34, 30, 255), 2.0f);
    if (thr > 0.0f) draw->AddRectFilled(pPos, ImVec2(pPos.x + halfW * thr, pPos.y + 6.0f), IM_COL32(46, 226, 98, 255), 2.0f);
    ImVec2 bPos(pPos.x + halfW + 8.0f, pPos.y);
    draw->AddRectFilled(bPos, ImVec2(bPos.x + halfW, bPos.y + 6.0f), IM_COL32(38, 26, 26, 255), 2.0f);
    if (brk > 0.0f) draw->AddRectFilled(bPos, ImVec2(bPos.x + halfW * brk, bPos.y + 6.0f), IM_COL32(244, 52, 42, 255), 2.0f);
    ImGui::Dummy(ImVec2(barW, 7.0f));

    ImGui::End();
}

void shutdownImGui() {
    if (!ImGui::GetCurrentContext()) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void renderGrandPrix() {
    if (phase == SessionPhase::Practice) return;
    const auto size = ImGui::GetIO().DisplaySize;

    if (phase == SessionPhase::Menu) {
        ImGui::SetNextWindowPos(ImVec2(28.0f, size.y * 0.5f), ImGuiCond_Always, ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.93f);
        ImGui::SetNextWindowSize(ImVec2(std::min(430.0f, size.x - 40.0f), 0.0f));
        ImGui::Begin("##GrandPrixMenu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);

        ImGui::TextColored(ImVec4(1.0f, 0.24f, 0.20f, 1.0f), "FORMULA 1  |  2026 SEASON");
        ImGui::SameLine();
        graphicsSettings();
        ImGui::SetWindowFontScale(1.25f);
        const auto& catalog = circuitCatalog();
        ImGui::TextUnformatted(catalog[selectedCircuit].event.c_str());
        ImGui::SetWindowFontScale(1.0f);
        if (ImGui::BeginCombo("Circuit", catalog[selectedCircuit].name.c_str())) {
            for (int i = 0; i < static_cast<int>(catalog.size()); ++i) {
                if (ImGui::Selectable(catalog[i].name.c_str(), i == selectedCircuit) && i != selectedCircuit)
                    selectCircuit(i);
            }
            ImGui::EndCombo();
        }
        ImGui::TextDisabled("%.3f km  |  20 Cars / 10 Teams", lapLength / 1000.0f);
        int menuPbComp = -1;
        LapRecord menuPb = personalRecords.overallBest(catalog[selectedCircuit].name, &menuPbComp);
        if (std::isfinite(menuPb.lapTime)) {
            ImGui::TextColored(ImVec4(0.82f, 0.56f, 1.0f, 1.0f), "Personal Best: %s (%s)",
                               formatLapTime(menuPb.lapTime).c_str(),
                               TIRE_COMPOUNDS[std::clamp(menuPbComp, 0, 4)].name);
        }
        const int fullLaps = catalog[selectedCircuit].fullLaps;
        ImGui::Separator();
        ImGui::Spacing();

        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];
        ImVec4 teamCol(team.uiColor.r, team.uiColor.g, team.uiColor.b, 1.0f);

        ImGui::TextUnformatted("Select Driver");
        if (ImGui::Button("<", ImVec2(28, 0))) selectedDriver = (selectedDriver + CAR_COUNT - 1) % CAR_COUNT;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-36.0f);
        char preview[96];
        std::snprintf(preview, sizeof(preview), "#%d %s  -  %s", drv.driverNumber, drv.driverName, team.name);
        if (ImGui::BeginCombo("##DriverCombo", preview)) {
            for (int i = 0; i < CAR_COUNT; ++i) {
                const auto& d = CAR_SETUPS[i];
                const auto& t = TEAMS[d.teamIndex];
                char label[96];
                std::snprintf(label, sizeof(label), "P%-2d  #%-2d %-17s  %s", i + 1, d.driverNumber, d.driverName, t.name);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(t.uiColor.r, t.uiColor.g, t.uiColor.b, 1.0f));
                if (ImGui::Selectable(label, i == selectedDriver)) selectedDriver = i;
                ImGui::PopStyleColor();
                if (i == selectedDriver) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button(">", ImVec2(28, 0))) selectedDriver = (selectedDriver + 1) % CAR_COUNT;

        ImGui::ColorButton("##MenuTeamSwatch", teamCol,
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(14, 14));
        ImGui::SameLine();
        ImGui::TextColored(teamCol, "%s", team.name);
        ImGui::SameLine();
        ImGui::TextDisabled("|  Grid P%d  |  Car #%d  |  Pit Box %d",
                            selectedDriver + 1, drv.driverNumber, drv.teamIndex + 1);

        ImGui::Spacing();
        ImGui::TextUnformatted("Race Distance");
        for (int laps : {5, 10, 20, fullLaps}) {
            if (laps != 5) ImGui::SameLine();
            std::string label = laps == fullLaps ? "Full (" + std::to_string(laps) + ")" : std::to_string(laps) + " Laps";
            ImGui::RadioButton(label.c_str(), &raceLaps, laps);
        }

        ImGui::Spacing();
        ImGui::TextUnformatted("Starting Tyres");
        for (int c = 0; c < 3; ++c) {
            if (c != 0) ImGui::SameLine();
            const auto& tc = TIRE_COMPOUNDS[c];
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(tc.color.r, tc.color.g, tc.color.b, 1.0f));
            const char* shortNames[] = {"Soft", "Medium", "Hard"};
            ImGui::RadioButton(shortNames[c], &selectedStartTyre, c);
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::TextUnformatted("Fuel Load");
        int fuelIdx = static_cast<int>(playerFuelLoad);
        char lightLbl[40], stdLbl[40], heavyLbl[40];
        std::snprintf(lightLbl, sizeof(lightLbl), "Light (%.1f kg)", raceFuelLoadKg(raceLaps, FuelLoad::Light));
        std::snprintf(stdLbl, sizeof(stdLbl), "Standard (%.1f kg)", raceFuelLoadKg(raceLaps, FuelLoad::Standard));
        std::snprintf(heavyLbl, sizeof(heavyLbl), "Heavy (%.1f kg)", raceFuelLoadKg(raceLaps, FuelLoad::Heavy));
        ImGui::RadioButton(lightLbl, &fuelIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton(stdLbl, &fuelIdx, 1);
        ImGui::SameLine();
        ImGui::RadioButton(heavyLbl, &fuelIdx, 2);
        playerFuelLoad = static_cast<FuelLoad>(fuelIdx);

        ImGui::Spacing();
        ImGui::TextUnformatted("AI Difficulty");
        int menuDiff = static_cast<int>(aiDifficulty);
        for (int d = 0; d < AI_DIFFICULTY_COUNT; ++d) {
            if (d != 0) ImGui::SameLine();
            if (ImGui::RadioButton(AI_DIFFICULTIES[d].name, &menuDiff, d)) {
                applyAiDifficulty(static_cast<AiDifficulty>(d));
            }
        }

        ImGui::Spacing();
        ImGui::TextUnformatted("Start Camera");
        const char* camLabels[] = {"Chase", "Cockpit", "T-Cam"};
        for (int c = 0; c < 3; ++c) {
            if (c != 0) ImGui::SameLine();
            ImGui::RadioButton(camLabels[c], &selectedStartCamera, c);
        }

        ImGui::Spacing();
        int gIdx = static_cast<int>(gearboxMode);
        ImGui::TextUnformatted("Gearbox");
        ImGui::RadioButton("Automatic", &gIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Manual (Up/Down)", &gIdx, 1);
        gearboxMode = static_cast<GearboxMode>(gIdx);

        int srcIdx = static_cast<int>(gamepad.source);
        ImGui::TextUnformatted("Controls");
        ImGui::RadioButton("Auto (Both)##MenuCtrl", &srcIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Keyboard##MenuCtrl", &srcIdx, 1);
        ImGui::SameLine();
        ImGui::RadioButton("Gamepad / Wheel##MenuCtrl", &srcIdx, 2);
        gamepad.source = static_cast<GamepadState::InputSource>(srcIdx);

        int clutchIdx = manualClutchMode ? 1 : 0;
        ImGui::TextUnformatted("Launch Clutch");
        ImGui::RadioButton("Auto Clutch (Ctrl optional)", &clutchIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Manual (Left Ctrl)", &clutchIdx, 1);
        manualClutchMode = (clutchIdx == 1);

        int pitModeIdx = (pitAssistMode == PitAssistMode::Assisted) ? 0 : 1;
        ImGui::TextUnformatted("Pit Stop Control");
        ImGui::RadioButton("Assisted (Auto Entry & Exit)", &pitModeIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Manual", &pitModeIdx, 1);
        pitAssistMode = (pitModeIdx == 0) ? PitAssistMode::Assisted : PitAssistMode::Manual;

        int dmgIdx = static_cast<int>(damageMode);
        ImGui::TextUnformatted("Damage Realism");
        ImGui::RadioButton("None##Dmg", &dmgIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Low##Dmg", &dmgIdx, 1);
        ImGui::SameLine();
        ImGui::RadioButton("Medium##Dmg", &dmgIdx, 2);
        ImGui::SameLine();
        ImGui::RadioButton("Ultra-Realistic##Dmg", &dmgIdx, 3);
        damageMode = static_cast<DamageMode>(dmgIdx);

        int tlIdx = static_cast<int>(trackLimitsMode);
        ImGui::TextUnformatted("Track Limits (Excursions)");
        ImGui::RadioButton("None##TL", &tlIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Softened (3x)##TL", &tlIdx, 1);
        ImGui::SameLine();
        ImGui::RadioButton("Ultra-Realistic##TL", &tlIdx, 2);
        trackLimitsMode = static_cast<TrackLimitsMode>(tlIdx);

        int weatherIdx = dynamicWeatherStart ? 1 : 0;
        ImGui::TextUnformatted("Weather");
        ImGui::RadioButton("Dry Clear", &weatherIdx, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Dynamic Weather", &weatherIdx, 1);
        dynamicWeatherStart = (weatherIdx == 1);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.10f, 0.09f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.14f, 0.12f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.60f, 0.07f, 0.07f, 1.0f));
        if (ImGui::Button("START GRAND PRIX", ImVec2(-1, 40))) phase = SessionPhase::RaceSetup;
        ImGui::PopStyleColor(3);
        char setupBtn[96];
        std::snprintf(setupBtn, sizeof(setupBtn), "Car Setup / Garage  (Wings %.0f/%.0f | Bias %.0f%% | Diff %.0f%%)",
                      playerSetup.frontWing, playerSetup.rearWing, playerSetup.brakeBias, playerSetup.differentialLock);
        if (ImGui::Button(setupBtn, ImVec2(-1, 30))) {
            garageReturnPhase = SessionPhase::Menu;
            phase = SessionPhase::Garage;
        }
        if (ImGui::Button("Free Practice / Explore Circuit", ImVec2(-1, 28))) startSession(true);
        ImGui::Spacing();
        ImGui::TextDisabled("Grid: W RPM | Left Ctrl clutch | V camera | F4 replay | F2 menu");
        ImGui::End();
        return;
    }

    if (phase == SessionPhase::Garage) {
        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];
        ImVec4 teamCol(team.uiColor.r, team.uiColor.g, team.uiColor.b, 1.0f);

        ImGui::SetNextWindowPos(ImVec2(28.0f, size.y * 0.5f), ImGuiCond_Always, ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.94f);
        ImGui::SetNextWindowSize(ImVec2(std::min(470.0f, size.x - 40.0f), 0.0f));
        ImGui::Begin("##CarSetupGarage", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);

        ImGui::TextColored(ImVec4(1.0f, 0.24f, 0.20f, 1.0f), "GARAGE  |  ENGINEERING SETUP");
        ImGui::SetWindowFontScale(1.20f);
        ImGui::TextUnformatted("CAR SETUP");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::ColorButton("##GarageTeamSwatch", teamCol,
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(14, 14));
        ImGui::SameLine();
        ImGui::TextColored(teamCol, "#%d %s (%s)", drv.driverNumber, drv.driverName, team.name);
        ImGui::Separator();
        ImGui::Spacing();

        renderSetupControls(playerSetup, false);
        cars[selectedDriver].setup = playerSetup;

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.56f, 0.30f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.68f, 0.38f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.44f, 0.24f, 1.0f));
        const char* backLabel = garageReturnPhase == SessionPhase::RaceSetup
            ? "APPLY SETUP & RETURN TO GRID FORMAT"
            : "APPLY SETUP & RETURN TO MENU";
        if (ImGui::Button(backLabel, ImVec2(-1, 36))) {
            phase = garageReturnPhase;
        }
        ImGui::PopStyleColor(3);
        ImGui::End();
        return;
    }

    if (phase == SessionPhase::RaceSetup) {
        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];
        ImVec4 teamCol(team.uiColor.r, team.uiColor.g, team.uiColor.b, 1.0f);

        ImGui::SetNextWindowPos(ImVec2(28.0f, size.y * 0.5f), ImGuiCond_Always, ImVec2(0.0f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.94f);
        ImGui::SetNextWindowSize(ImVec2(std::min(460.0f, size.x - 40.0f), 0.0f));
        ImGui::Begin("##RaceGridSetup", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);

        ImGui::TextColored(ImVec4(1.0f, 0.24f, 0.20f, 1.0f), "GRAND PRIX  |  STARTING GRID FORMAT");
        ImGui::SetWindowFontScale(1.18f);
        ImGui::TextUnformatted("CHOOSE GRID / QUALIFYING MODE");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextColored(teamCol, "#%d %s (%s)", drv.driverNumber, drv.driverName, team.name);
        ImGui::SameLine();
        ImGui::TextDisabled("|  %d Laps  |  %s", raceLaps, TIRE_COMPOUNDS[selectedStartTyre].name);
        ImGui::Separator();
        ImGui::Spacing();

        int modeInt = static_cast<int>(selectedGridMode);
        ImGui::RadioButton("Basic Grid Order (Default P1-P20)", &modeInt, 0);
        ImGui::Indent(22.0f);
        ImGui::TextDisabled("Jump straight to the 5-light standing start in default P1-P20 order (P%d).",
                            selectedDriver + 1);
        ImGui::Unindent(22.0f);
        ImGui::Spacing();

        ImGui::RadioButton("One-Shot Qualifying (1-Lap Free Lap - Ghost Cars)", &modeInt, 1);
        ImGui::Indent(22.0f);
        ImGui::TextDisabled("One flying lap on an open track. The other 19 drivers run as");
        ImGui::TextDisabled("non-colliding ghost cars to set the full P1-P20 starting grid.");
        ImGui::Unindent(22.0f);
        ImGui::Spacing();

        ImGui::RadioButton("Knockout Qualifying (Q1 / Q2 / Q3 - 3 x 1 Lap)", &modeInt, 2);
        ImGui::Indent(22.0f);
        ImGui::TextDisabled("Official F1 knockout format (1 flying lap per stage, ghost rivals):");
        ImGui::TextDisabled("Q1: 20 cars (bottom 5 out) -> Q2: 15 (bottom 5 out) -> Q3: Top 10 Pole.");
        ImGui::Unindent(22.0f);
        selectedGridMode = static_cast<GridMode>(modeInt);

        if (selectedGridMode != GridMode::Basic) {
            ImGui::Spacing();
            ImGui::Checkbox("Show translucent ghost cars on track", &showGhostCars);
            ImGui::TextDisabled("Qualifying runs on fresh Soft tyres with free DRS on the main straight.");
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        const char* goLabel = selectedGridMode == GridMode::Basic ? "GO TO STARTING GRID (LIGHTS OUT)"
                            : selectedGridMode == GridMode::OneShotQuali ? "START ONE-SHOT QUALIFYING"
                            : "START Q1 QUALIFYING (20 DRIVERS)";
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.10f, 0.09f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.14f, 0.12f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.60f, 0.07f, 0.07f, 1.0f));
        if (ImGui::Button(goLabel, ImVec2(-1, 40))) {
            if (selectedGridMode == GridMode::Basic) startSession(false, true);
            else startQualifying(selectedGridMode);
        }
        ImGui::PopStyleColor(3);
        if (ImGui::Button("Tune Car Setup (Garage)", ImVec2(-1, 28))) {
            garageReturnPhase = SessionPhase::RaceSetup;
            phase = SessionPhase::Garage;
        }
        if (ImGui::Button("Back to Main Menu", ImVec2(-1, 28))) phase = SessionPhase::Menu;
        ImGui::End();
        return;
    }

    if (phase == SessionPhase::Qualifying) {
        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];
        const CarState& me = cars[selectedDriver];
        const ImVec4 purple(0.82f, 0.54f, 1.0f, 1.0f);
        const ImVec4 green(0.35f, 0.94f, 0.56f, 1.0f);
        const ImVec4 yellow(1.0f, 0.84f, 0.30f, 1.0f);
        const ImVec4 red(1.0f, 0.30f, 0.26f, 1.0f);

        int activeCount = 0;
        int provisionalPos = 1;
        for (int i = 0; i < CAR_COUNT; ++i) {
            if (!qualiActive[i]) continue;
            ++activeCount;
            if (i == selectedDriver) continue;
            bool iFin = std::isfinite(qualiCurrentTime[i]);
            bool meFin = std::isfinite(qualiCurrentTime[selectedDriver]);
            if (iFin && !meFin) ++provisionalPos;
            else if (iFin && meFin && qualiCurrentTime[i] < qualiCurrentTime[selectedDriver]) ++provisionalPos;
            else if (!iFin && !meFin && cars[i].timing.raceProgress() > me.timing.raceProgress()) ++provisionalPos;
        }
        int cutLine = qualiRound == 1 ? 15 : qualiRound == 2 ? 10 : activeCount;
        bool inDanger = (qualiRound == 1 || qualiRound == 2) && provisionalPos > cutLine;

        ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, 14.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.92f);
        ImGui::Begin("##QualiHUD", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);

        const char* roundBanner = qualiRound == 0 ? "ONE-SHOT QUALIFYING  |  1 FLYING LAP"
                                : qualiRound == 1 ? "QUALIFYING Q1  |  TOP 15 ADVANCE"
                                : qualiRound == 2 ? "QUALIFYING Q2  |  TOP 10 ADVANCE"
                                                  : "QUALIFYING Q3  |  POLE POSITION SHOOTOUT";
        ImGui::TextColored(purple, "%s", roundBanner);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(team.uiColor.r, team.uiColor.g, team.uiColor.b, 1.0f),
                           "  |  #%d %s", drv.driverNumber, drv.driverCode);

        if (me.timing.completedLaps < 0) {
            ImGui::TextColored(yellow, "APPROACHING START/FINISH LINE  -  BUILD SPEED FOR FLYING LAP");
        } else {
            double elapsed = std::isfinite(me.timing.lapStartedAt) ? (raceTime - me.timing.lapStartedAt) : 0.0;
            ImGui::Text("FLYING LAP  %s", formatLapTime(elapsed).c_str());
            ImGui::SameLine();
            ImGui::TextColored(inDanger ? red : green, "  |  PROVISIONAL P%d / %d%s",
                               provisionalPos, activeCount, inDanger ? " (KNOCKOUT ZONE)" : "");
        }

        ImGui::TextDisabled("Sectors:");
        for (size_t s = 0; s < me.timing.sectors.size(); ++s) {
            ImGui::SameLine();
            const auto& sec = me.timing.sectors[s];
            if (std::isfinite(sec.last)) {
                ImVec4 c = sec.last <= sessionBestSectors[s] + 1e-6 ? purple : (sec.wasPersonalBest ? green : yellow);
                ImGui::TextColored(c, "S%zu %.3f", s + 1, sec.last);
            } else {
                ImGui::TextDisabled("S%zu --", s + 1);
            }
        }
        ImGui::SameLine();
        if (me.rules.drsActive) ImGui::TextColored(green, " | DRS OPEN");
        else if (me.rules.drsAvailable) ImGui::TextColored(yellow, " | DRS READY (Q)");
        else ImGui::TextDisabled(" | ERS %.0f%%", me.rules.battery * 100.0f);

        ImGui::TextDisabled("Q: DRS (Free) | Alt: ERS | 7/8/9: Engine | R: Restart | V: Cam | F2: Menu");
        ImGui::End();
        return;
    }

    if (phase == SessionPhase::QualiResults) {
        const ImVec4 purple(0.82f, 0.54f, 1.0f, 1.0f);
        const ImVec4 green(0.38f, 0.92f, 0.56f, 1.0f);
        const ImVec4 red(1.0f, 0.34f, 0.30f, 1.0f);
        const ImVec4 gold(1.0f, 0.84f, 0.24f, 1.0f);

        ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.95f);
        ImGui::SetNextWindowSize(ImVec2(std::min(640.0f, size.x - 24.0f), 0.0f));
        ImGui::Begin("##QualiResults", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);

        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];

        if (!qualiComplete) {
            // Intermediate Q1 or Q2 classification showing Advancing vs Knocked Out
            int cut = qualiRound == 1 ? 15 : 10;
            int playerRank = 1;
            for (int r = 0; r < static_cast<int>(qualiRoundRanking.size()); ++r) {
                if (qualiRoundRanking[r] == selectedDriver) { playerRank = r + 1; break; }
            }
            ImGui::TextColored(green, "QUALIFYING Q%d COMPLETE  -  YOU ADVANCED TO Q%d (P%d)",
                               qualiRound, qualiRound + 1, playerRank);
            ImGui::Text("#%d %s (%s)  |  Q%d Lap: %s",
                        drv.driverNumber, drv.driverName, team.name,
                        qualiRound, formatLapTime(qualiRoundTimes[selectedDriver][qualiRound - 1]).c_str());
            ImGui::Separator();

            float tableH = std::min(340.0f, std::max(180.0f, size.y - 240.0f));
            if (ImGui::BeginTable("QualiRoundTable", 5,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                                  ImVec2(0.0f, tableH))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Pos", ImGuiTableColumnFlags_WidthFixed, 38.0f);
                ImGui::TableSetupColumn("Driver", ImGuiTableColumnFlags_WidthStretch, 1.5f);
                ImGui::TableSetupColumn("Team", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableSetupColumn("Lap Time", ImGuiTableColumnFlags_WidthFixed, 84.0f);
                ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 88.0f);
                ImGui::TableHeadersRow();
                double best = qualiRoundRanking.empty() ? NO_TIME : qualiCurrentTime[qualiRoundRanking.front()];
                for (int r = 0; r < static_cast<int>(qualiRoundRanking.size()); ++r) {
                    int idx = qualiRoundRanking[r];
                    const auto& d = CAR_SETUPS[idx];
                    const auto& t = TEAMS[d.teamIndex];
                    bool out = r >= cut;
                    ImGui::TableNextRow();
                    if (idx == selectedDriver) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(53, 89, 128, 125));
                    } else if (out) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(110, 26, 26, 85));
                    }
                    ImGui::TableNextColumn();
                    ImGui::Text("P%d", r + 1);
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImVec4(t.uiColor.r, t.uiColor.g, t.uiColor.b, 1.0f),
                                       "#%d %s", d.driverNumber, d.driverName);
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", t.name);
                    ImGui::TableNextColumn();
                    if (r == 0) ImGui::TextColored(purple, "%s", formatLapTime(qualiCurrentTime[idx]).c_str());
                    else ImGui::Text("+%.3fs", std::max(0.0, qualiCurrentTime[idx] - best));
                    ImGui::TableNextColumn();
                    if (out) ImGui::TextColored(red, "OUT (Q%d)", qualiRound);
                    else ImGui::TextColored(green, "ADVANCES");
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            const char* nextBtn = qualiRound == 1 ? "START Q2 (TOP 15 DRIVERS)" : "START Q3 POLE SHOOTOUT (TOP 10)";
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.10f, 0.09f, 1.0f));
            if (ImGui::Button(nextBtn, ImVec2(320.0f, 36.0f))) startQualifyingRound(qualiRound + 1);
            ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Retry Round", ImVec2(130.0f, 36.0f))) startQualifyingRound(qualiRound);
            ImGui::SameLine();
            if (ImGui::Button("Main Menu", ImVec2(-1.0f, 36.0f))) enterMenu();
        } else {
            // Final P1-P20 Starting Grid after Qualifying
            int playerGrid = 1;
            for (int p = 0; p < CAR_COUNT; ++p) {
                if (raceGridOrder[p] == selectedDriver) { playerGrid = p + 1; break; }
            }
            if (playerGrid == 1) {
                ImGui::TextColored(purple, "POLE POSITION!  -  FINAL STARTING GRID");
            } else if (qualiPlayerEliminated) {
                ImGui::TextColored(red, "KNOCKED OUT IN Q%d (P%d)  -  FINAL STARTING GRID",
                                   qualiPlayerElimRound, playerGrid);
            } else {
                ImGui::TextColored(gold, "QUALIFYING COMPLETE  -  FINAL STARTING GRID");
            }
            ImGui::Text("Your Grid Slot: P%d  |  #%d %s (%s)  |  %d Laps",
                        playerGrid, drv.driverNumber, drv.driverName, team.name, raceLaps);
            ImGui::Separator();

            bool knockout = (selectedGridMode == GridMode::KnockoutQuali);
            int cols = knockout ? 6 : 5;
            float tableH = std::min(360.0f, std::max(180.0f, size.y - 245.0f));
            if (ImGui::BeginTable("FinalGridTable", cols,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                                  ImVec2(0.0f, tableH))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Grid", ImGuiTableColumnFlags_WidthFixed, 40.0f);
                ImGui::TableSetupColumn("Driver", ImGuiTableColumnFlags_WidthStretch, 1.4f);
                ImGui::TableSetupColumn("Team", ImGuiTableColumnFlags_WidthStretch, 0.9f);
                if (knockout) {
                    ImGui::TableSetupColumn("Q1", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                    ImGui::TableSetupColumn("Q2", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                    ImGui::TableSetupColumn("Q3", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                } else {
                    ImGui::TableSetupColumn("Lap Time", ImGuiTableColumnFlags_WidthFixed, 82.0f);
                    ImGui::TableSetupColumn("Gap", ImGuiTableColumnFlags_WidthFixed, 78.0f);
                }
                ImGui::TableHeadersRow();
                double poleTime = qualiRoundTimes[raceGridOrder[0]][knockout ? 2 : 0];
                for (int p = 0; p < CAR_COUNT; ++p) {
                    int idx = raceGridOrder[p];
                    const auto& d = CAR_SETUPS[idx];
                    const auto& t = TEAMS[d.teamIndex];
                    ImGui::TableNextRow();
                    if (idx == selectedDriver) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(53, 89, 128, 125));
                    }
                    ImGui::TableNextColumn();
                    if (p == 0) ImGui::TextColored(purple, "P1");
                    else ImGui::Text("P%d", p + 1);
                    ImGui::TableNextColumn();
                    ImGui::TextColored(ImVec4(t.uiColor.r, t.uiColor.g, t.uiColor.b, 1.0f),
                                       "#%d %s", d.driverNumber, d.driverName);
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", t.name);
                    if (knockout) {
                        for (int q = 0; q < 3; ++q) {
                            ImGui::TableNextColumn();
                            double qt = qualiRoundTimes[idx][q];
                            if (std::isfinite(qt)) {
                                if (q == 2 && p == 0) ImGui::TextColored(purple, "%s", formatLapTime(qt).c_str());
                                else ImGui::TextUnformatted(formatLapTime(qt).c_str());
                            } else {
                                ImGui::TextDisabled("--");
                            }
                        }
                    } else {
                        double lt = qualiRoundTimes[idx][0];
                        ImGui::TableNextColumn();
                        if (!std::isfinite(lt)) ImGui::TextColored(red, "DNF");
                        else if (p == 0) ImGui::TextColored(purple, "%s", formatLapTime(lt).c_str());
                        else ImGui::TextUnformatted(formatLapTime(lt).c_str());
                        ImGui::TableNextColumn();
                        if (!std::isfinite(lt)) ImGui::TextColored(red, "NO TIME");
                        else if (p == 0) ImGui::TextColored(purple, "POLE");
                        else ImGui::Text("+%.3fs", std::max(0.0, lt - poleTime));
                    }
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            ImGui::BeginDisabled(!Replay::canStart());
            if (ImGui::Button("Instant Replay (F4)", ImVec2(-1.0f, 34.0f))) Replay::start();
            ImGui::EndDisabled();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.10f, 0.09f, 1.0f));
            if (ImGui::Button("PROCEED TO STARTING GRID (LIGHTS OUT)", ImVec2(320.0f, 38.0f))) {
                startSession(false, false);
            }
            ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Retry Qualifying", ImVec2(145.0f, 38.0f))) startQualifying(selectedGridMode);
            ImGui::SameLine();
            if (ImGui::Button("Main Menu", ImVec2(-1.0f, 38.0f))) enterMenu();
        }
        ImGui::End();
        return;
    }

    if (phase == SessionPhase::Finished) {
        const auto order = finalClassification();
        int playerPos = 1;
        for (int i = 0; i < CAR_COUNT; ++i) {
            if (order[i] == selectedDriver) { playerPos = i + 1; break; }
        }
        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];
        double playerTotal = finishTimes[selectedDriver] + cars[selectedDriver].rules.penaltyPending;
        double winnerEffective = finishTimes[order[0]] + cars[order[0]].rules.penaltyPending;

        ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.95f);
        ImGui::SetNextWindowSize(ImVec2(std::min(560.0f, size.x - 24.0f), 0.0f));
        ImGui::Begin("##GrandPrixResults", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);

        bool playerRetired = cars[selectedDriver].retired;
        bool playerDsq = cars[selectedDriver].disqualified;
        ImVec4 bannerCol = (playerRetired || playerDsq) ? ImVec4(1.0f, 0.26f, 0.22f, 1.0f)
                         : playerPos == 1 ? ImVec4(1.0f, 0.84f, 0.22f, 1.0f)
                         : playerPos <= 3 ? ImVec4(0.45f, 0.92f, 0.62f, 1.0f)
                                          : ImVec4(0.92f, 0.94f, 0.98f, 1.0f);
        const char* bannerTxt = playerDsq      ? "BLACK FLAG  -  DISQUALIFIED (NO MANDATORY PIT STOP)"
                              : playerRetired  ? "RETIRED FROM RACE (DNF)  -  CLASSIFICATION"
                              : playerPos == 1 ? "CHEQUERED FLAG  -  GRAND PRIX WINNER!"
                                               : "CHEQUERED FLAG  -  RACE CLASSIFICATION";
        ImGui::TextColored(bannerCol, "%s", bannerTxt);
        ImGui::Separator();
        if (playerDsq) {
            ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.26f, 1.0f),
                               "DSQ (No Mandatory Pit Stop)  #%d %s (%s)  |  Pit Stops: 0 / 1 Required",
                               drv.driverNumber, drv.driverName, team.name);
            ImGui::Text("Best Lap: %s", formatLapTime(cars[selectedDriver].timing.bestLap).c_str());
        } else if (playerRetired) {
            int doneLaps = std::max(0, cars[selectedDriver].timing.completedLaps);
            ImGui::TextColored(ImVec4(1.0f, 0.36f, 0.30f, 1.0f),
                               "DNF (%s)  #%d %s (%s)  |  Laps: %d / %d",
                               cars[selectedDriver].retireReason, drv.driverNumber, drv.driverName, team.name,
                               doneLaps, raceLaps);
            ImGui::Text("Best Lap: %s", formatLapTime(cars[selectedDriver].timing.bestLap).c_str());
        } else {
            ImGui::Text("P%d  #%d %s (%s)  |  %d Laps", playerPos, drv.driverNumber, drv.driverName, team.name, raceLaps);
            if (cars[selectedDriver].rules.penaltyPending > 0.0f) {
                ImGui::Text("Total Time: %s (+%.0fs pen)  |  Best Lap: %s",
                            formatLapTime(playerTotal).c_str(), cars[selectedDriver].rules.penaltyPending,
                            formatLapTime(cars[selectedDriver].timing.bestLap).c_str());
            } else {
                ImGui::Text("Total Time: %s  |  Best Lap: %s",
                            formatLapTime(playerTotal).c_str(),
                            formatLapTime(cars[selectedDriver].timing.bestLap).c_str());
            }
        }
        ImGui::Spacing();

        float tableH = std::min(320.0f, std::max(160.0f, size.y - 260.0f));
        if (ImGui::BeginTable("ResultsTable", 5,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                              ImVec2(0.0f, tableH))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Pos", ImGuiTableColumnFlags_WidthFixed, 34.0f);
            ImGui::TableSetupColumn("Driver", ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableSetupColumn("Team", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Time / Gap", ImGuiTableColumnFlags_WidthFixed, 92.0f);
            ImGui::TableSetupColumn("Best Lap", ImGuiTableColumnFlags_WidthFixed, 76.0f);
            ImGui::TableHeadersRow();
            for (int r = 0; r < CAR_COUNT; ++r) {
                int idx = order[r];
                const auto& d = CAR_SETUPS[idx];
                const auto& t = TEAMS[d.teamIndex];
                ImGui::TableNextRow();
                if (idx == selectedDriver) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(53, 89, 128, 120));
                }
                ImGui::TableNextColumn();
                if (cars[idx].disqualified) ImGui::TextColored(ImVec4(1.0f, 0.22f, 0.20f, 1.0f), "DSQ");
                else if (cars[idx].retired) ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.26f, 1.0f), "DNF");
                else ImGui::Text("P%d", r + 1);
                ImGui::TableNextColumn();
                ImGui::TextColored(ImVec4(t.uiColor.r, t.uiColor.g, t.uiColor.b, (cars[idx].retired || cars[idx].disqualified) ? 0.55f : 1.0f),
                                   "#%d %s", d.driverNumber, d.driverName);
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", t.name);
                ImGui::TableNextColumn();
                if (cars[idx].disqualified) {
                    ImGui::TextColored(ImVec4(1.0f, 0.22f, 0.20f, 1.0f), "DSQ (No Pit)");
                } else if (cars[idx].retired) {
                    ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.26f, 1.0f), "DNF (%s)", cars[idx].retireReason);
                } else if (std::isfinite(finishTimes[idx])) {
                    double eff = finishTimes[idx] + cars[idx].rules.penaltyPending;
                    if (r == 0) ImGui::TextUnformatted(formatLapTime(eff).c_str());
                    else if (cars[idx].timing.completedLaps < cars[order[0]].timing.completedLaps) {
                        int down = cars[order[0]].timing.completedLaps - cars[idx].timing.completedLaps;
                        ImGui::Text("+%d Lap%s", down, down == 1 ? "" : "s");
                    } else {
                        ImGui::Text("+%.3fs", std::max(0.0, eff - winnerEffective));
                    }
                } else {
                    ImGui::TextDisabled("Running");
                }
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(formatLapTime(cars[idx].timing.bestLap).c_str());
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(!Replay::canStart());
        if (ImGui::Button("Instant Replay (F4)", ImVec2(-1.0f, 34.0f))) Replay::start();
        ImGui::EndDisabled();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.10f, 0.09f, 1.0f));
        if (ImGui::Button("Restart Grand Prix", ImVec2(260.0f, 34.0f))) startSession(false, false);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Race Setup Menu", ImVec2(-1.0f, 34.0f))) enterMenu();
        ImGui::End();
        return;
    }

    // Grid start gantry + launch telemetry, or compact in-race lap/position pill
    bool showStartGantry = phase == SessionPhase::Grid || clutchHeld || (phase == SessionPhase::Racing && raceTime-control.restartTime < 2.8);
    ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, 14.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.92f);
    ImGui::SetNextWindowSize(ImVec2(showStartGantry ? std::min(380.0f, size.x - 16.0f) : 0.0f, 0.0f));
    ImGui::Begin("##GrandPrixHUD", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);

    if (phase==SessionPhase::Racing) {
        if (control.flag==ControlFlag::Red) {
            ImGui::TextColored(ImVec4(1,.24f,.2f,1),"RED FLAG  |  Restart grid in %.0fs",std::ceil(8-control.elapsed));
            ImGui::TextColored(ImVec4(0.42f, 0.92f, 0.62f, 1.0f),
                               "GARAGE SERVICE: Repairing car & fitting fresh tyres for restart");
        } else if (neutralised()) {
            const char* status = control.flag==ControlFlag::VSC ? "VIRTUAL SAFETY CAR"
                : control.flag==ControlFlag::Returning ? "SAFETY CAR IN THIS LAP" : "SAFETY CAR";
            ImGui::TextColored(ImVec4(1,.8f,.1f,1),"%s  |  NO OVERTAKING",status);
            ImGui::Text("Target %.0f km/h   |   Pit entry %s",control.limits[selectedDriver]*3.6f,
                        pitEntryClosed() ? "CLOSED" : "OPEN");
            if (control.flag==ControlFlag::VSC) ImGui::Text("VSC delta   %+.2f s",control.vscDelta[selectedDriver]);
        } else if (control.blue[selectedDriver]) {
            ImGui::TextColored(ImVec4(.30f,.65f,1,1),"BLUE FLAG  |  Let the lapping car through");
        }
        if (trackLimitsMode != TrackLimitsMode::Off && control.infringements[selectedDriver]) {
            int perPen = (trackLimitsMode == TrackLimitsMode::Softened) ? 9 : 3;
            ImGui::Text("Track limits   %d excursions (%d = +5s)", control.infringements[selectedDriver], perPen);
        }
    }
    if (showStartGantry) {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        float gantryW = 356.0f, gantryH = 74.0f;
        draw->AddRectFilled(pos, ImVec2(pos.x + gantryW, pos.y + gantryH), IM_COL32(16, 18, 22, 240), 8.0f);
        draw->AddRect(pos, ImVec2(pos.x + gantryW, pos.y + gantryH), IM_COL32(70, 76, 86, 200), 8.0f, 0, 1.5f);
        for (int i = 0; i < 5; ++i) {
            float cx = pos.x + 42.0f + i * 68.0f;
            draw->AddRectFilled(ImVec2(cx - 21.0f, pos.y + 6.0f), ImVec2(cx + 21.0f, pos.y + gantryH - 6.0f),
                                IM_COL32(28, 30, 36, 255), 5.0f);
            bool lit = phase == SessionPhase::Grid && litStartLights >= i + 1;
            for (float cy : {pos.y + 23.0f, pos.y + 51.0f}) {
                if (lit) {
                    draw->AddCircleFilled(ImVec2(cx, cy), 16.0f, IM_COL32(255, 40, 25, 65), 24);
                    draw->AddCircleFilled(ImVec2(cx, cy), 11.5f, IM_COL32(255, 36, 28, 255), 24);
                    draw->AddCircleFilled(ImVec2(cx - 2.5f, cy - 2.5f), 4.0f, IM_COL32(255, 195, 180, 220), 16);
                } else {
                    draw->AddCircleFilled(ImVec2(cx, cy), 11.5f, IM_COL32(52, 34, 34, 255), 24);
                }
            }
        }
        ImGui::Dummy(ImVec2(gantryW, gantryH + 4.0f));

        if (phase == SessionPhase::Grid || clutchHeld) {
            // 15-LED F1 steering-wheel rev strip + optimal launch window bar
            ImVec2 barPos = ImGui::GetCursorScreenPos();
            float barW = gantryW;
            const int ledCount = 15;
            float ledGap = 4.0f;
            float ledW = (barW - ledGap * (ledCount - 1)) / ledCount;
            for (int k = 0; k < ledCount; ++k) {
                float frac = static_cast<float>(k + 1) / ledCount;
                bool on = gridRevs >= frac - 0.04f;
                ImU32 col = k < 5  ? (on ? IM_COL32(42, 232, 92, 255)  : IM_COL32(26, 48, 32, 255))
                          : k < 10 ? (on ? IM_COL32(246, 56, 42, 255)  : IM_COL32(54, 28, 28, 255))
                                   : (on ? IM_COL32(58, 152, 255, 255) : IM_COL32(26, 38, 56, 255));
                float x0 = barPos.x + k * (ledW + ledGap);
                draw->AddRectFilled(ImVec2(x0, barPos.y), ImVec2(x0 + ledW, barPos.y + 10.0f), col, 2.0f);
            }
            // Optimal RPM window indicator strip underneath LEDs
            float trackY = barPos.y + 15.0f;
            draw->AddRectFilled(ImVec2(barPos.x, trackY), ImVec2(barPos.x + barW, trackY + 12.0f),
                                IM_COL32(26, 30, 36, 255), 3.0f);
            float optX0 = barPos.x + barW * LAUNCH_OPT_MIN;
            float optX1 = barPos.x + barW * LAUNCH_OPT_MAX;
            draw->AddRectFilled(ImVec2(optX0, trackY), ImVec2(optX1, trackY + 12.0f),
                                IM_COL32(36, 175, 86, 150), 2.0f);
            draw->AddRect(ImVec2(optX0, trackY), ImVec2(optX1, trackY + 12.0f),
                          IM_COL32(72, 245, 130, 230), 2.0f, 0, 1.5f);
            float needleX = barPos.x + barW * glm::clamp(gridRevs, 0.0f, 1.0f);
            bool inWindow = gridRevs >= LAUNCH_OPT_MIN && gridRevs <= LAUNCH_OPT_MAX;
            draw->AddRectFilled(ImVec2(needleX - 2.5f, trackY - 2.0f), ImVec2(needleX + 2.5f, trackY + 14.0f),
                                inWindow ? IM_COL32(120, 255, 155, 255) : IM_COL32(255, 255, 255, 255), 1.5f);
            ImGui::Dummy(ImVec2(barW, 32.0f));

            float rpm = 3800.0f + 8200.0f * gridRevs;
            ImVec4 rpmCol = inWindow ? ImVec4(0.32f, 0.96f, 0.54f, 1.0f)
                          : (gridRevs > LAUNCH_OPT_MAX ? ImVec4(1.0f, 0.36f, 0.28f, 1.0f) : ImVec4(0.88f, 0.92f, 0.96f, 1.0f));
            const bool gpLaunch = !gamepad.useKeyboard();
            const bool clutchHeldNow = gamepad.isKeyDown(InputAction::Clutch) ||
                                       (gamepad.useGamepad() && gamepad.clutch);
            const char* gearText = clutchHeldNow ? "1ST (CLUTCH)" : "NEUTRAL";
            ImGui::TextColored(rpmCol, "%s   %.0f RPM", gearText, rpm);
            ImGui::SameLine();
            ImGui::TextDisabled("  |  Optimal 9.4k-11.0k");

            const char* clutchKeyStr = InputBindings::keyName(gamepad.bindings.key(InputAction::Clutch));
            const char* thrKeyStr = InputBindings::keyName(gamepad.bindings.key(InputAction::Throttle));
            const char* clutchBtnStr = InputBindings::gamepadButtonName(gamepad.bindings.button(InputAction::Clutch));
            if (phase == SessionPhase::Grid) {
                if (jumpStartPenalty) {
                    ImGui::TextColored(ImVec4(1.0f, 0.28f, 0.24f, 1.0f), "JUMP START DETECTED (+5s PENALTY)");
                } else if (manualClutchMode) {
                    if (gpLaunch) {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f),
                                           "Hold %s (Clutch)  |  Feather RT in GREEN zone", clutchBtnStr);
                    } else {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f),
                                           "Hold %s (Clutch)  |  Feather %s in GREEN zone", clutchKeyStr, thrKeyStr);
                    }
                } else {
                    if (gpLaunch) {
                        ImGui::Text("Feather RT into GREEN zone  |  Hold %s for manual clutch", clutchBtnStr);
                    } else {
                        ImGui::Text("Feather %s into GREEN zone  |  Hold %s for manual clutch", thrKeyStr, clutchKeyStr);
                    }
                }
            } else {
                if (gpLaunch) {
                    ImGui::TextColored(ImVec4(0.30f, 1.0f, 0.50f, 1.0f),
                                       "LIGHTS OUT!  RELEASE %s TO LAUNCH!", clutchBtnStr);
                } else {
                    ImGui::TextColored(ImVec4(0.30f, 1.0f, 0.50f, 1.0f),
                                       "LIGHTS OUT!  RELEASE %s TO LAUNCH!", clutchKeyStr);
                }
            }
        } else {
            ImGui::TextColored(ImVec4(0.30f, 1.0f, 0.52f, 1.0f), "LIGHTS OUT AND AWAY WE GO!");
            if (launchEvaluated && !launchVerdict.empty()) {
                ImVec4 vCol = jumpStartPenalty ? ImVec4(1.0f, 0.28f, 0.24f, 1.0f)
                            : launchQuality >= 1.08f ? ImVec4(0.32f, 0.96f, 0.54f, 1.0f)
                            : ImVec4(1.0f, 0.72f, 0.24f, 1.0f);
                if (std::isfinite(reactionTime) && reactionTime > 0.001) {
                    ImGui::TextColored(vCol, "%s  |  Reaction %.2fs  |  %.0f RPM",
                                       launchVerdict.c_str(), reactionTime, 3800.0f + 8200.0f * launchRevs);
                } else {
                    ImGui::TextColored(vCol, "%s  |  %.0f RPM",
                                       launchVerdict.c_str(), 3800.0f + 8200.0f * launchRevs);
                }
            }
        }
    } else {
        const auto order = raceOrder();
        int pos = 1;
        for (int i = 0; i < CAR_COUNT; ++i) {
            if (order[i] == selectedDriver) { pos = i + 1; break; }
        }
        const auto& drv = CAR_SETUPS[selectedDriver];
        const auto& team = TEAMS[drv.teamIndex];
        int currentLap = std::clamp(cars[selectedDriver].timing.completedLaps + 1, 1, raceLaps);
        ImGui::Text("P%d/%d", pos, CAR_COUNT);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(team.uiColor.r, team.uiColor.g, team.uiColor.b, 1.0f),
                           "|  #%d %s", drv.driverNumber, drv.driverCode);
        ImGui::SameLine();
        if (currentLap == raceLaps && raceLaps > 1) {
            ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.25f, 1.0f), "|  FINAL LAP (%d / %d)", currentLap, raceLaps);
        } else {
            ImGui::Text("|  LAP %d / %d", currentLap, raceLaps);
        }
        if (raceLaps >= 2) {
            ImGui::SameLine();
            if (cars[selectedDriver].pitStopsCompleted >= 1) {
                ImGui::TextColored(ImVec4(0.38f, 0.92f, 0.56f, 1.0f), "|  PIT OK");
            } else if (currentLap >= raceLaps) {
                ImGui::TextColored(ImVec4(1.0f, 0.26f, 0.22f, 1.0f), "|  PIT 0/1 (DSQ RISK!)");
            } else {
                ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.24f, 1.0f), "|  PIT 0/1 REQ");
            }
        }
    }
    ImGui::End();
}

void renderReplayHud() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 22.f), ImGuiCond_Always, ImVec2(0.5f, 1.f));
    ImGui::SetNextWindowSize(ImVec2(std::min(460.f, display.x - 24.f), 0.f));
    ImGui::SetNextWindowBgAlpha(0.92f);
    ImGui::Begin("##InstantReplay", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_AlwaysAutoResize);
    const auto& driver = CAR_SETUPS[Replay::driver()];
    ImGui::TextColored(ImVec4(1.f, 0.35f, 0.2f, 1.f), "INSTANT REPLAY");
    ImGui::SameLine();
    ImGui::TextDisabled("TV %02d   #%d %s", Replay::cameraNumber(), driver.driverNumber, driver.driverName);

    float time = Replay::elapsed();
    ImGui::SetNextItemWidth(-1.f);
    if (ImGui::SliderFloat("##ReplayTime", &time, 0.f, Replay::duration(), "%.1f s", ImGuiSliderFlags_NoInput))
        Replay::seek(time);

    if (ImGui::Button(Replay::playing() ? "Pause" : "Play", ImVec2(58.f, 0.f))) Replay::togglePlayback();
    ImGui::SameLine();
    if (ImGui::Button(Replay::slowMotion() ? "0.5x" : "1x", ImVec2(48.f, 0.f)))
        Replay::setSlowMotion(!Replay::slowMotion());
    ImGui::SameLine();
    if (ImGui::Button("Return to session (Esc)")) Replay::stop();
    ImGui::TextDisabled("Space  Play / Pause     Left / Right  Seek 2 s");
    ImGui::End();
}

void renderPauseMenu() {
    if (!pauseMenuOpen) return;
    if (phase != SessionPhase::Grid && phase != SessionPhase::Racing &&
        phase != SessionPhase::Qualifying && phase != SessionPhase::Practice) {
        pauseMenuOpen = false;
        return;
    }

    const auto size = ImGui::GetIO().DisplaySize;
    auto* bgDraw = ImGui::GetBackgroundDrawList();
    bgDraw->AddRectFilled(ImVec2(0.0f, 0.0f), size, IM_COL32(8, 10, 16, 155));

    const auto& drv = CAR_SETUPS[selectedDriver];
    const auto& team = TEAMS[drv.teamIndex];
    ImVec4 teamCol(team.uiColor.r, team.uiColor.g, team.uiColor.b, 1.0f);

    ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.95f);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f));
    ImGui::Begin("##PauseMenu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_AlwaysAutoResize);

    const char* modeTitle = phase == SessionPhase::Qualifying ? "QUALIFYING"
                          : phase == SessionPhase::Practice   ? "FREE PRACTICE"
                          : phase == SessionPhase::Grid       ? "STARTING GRID"
                                                              : circuitCatalog()[selectedCircuit].event.c_str();
    ImGui::TextColored(ImVec4(1.0f, 0.24f, 0.20f, 1.0f), "SESSION PAUSED  |  %s", modeTitle);
    ImGui::SameLine();
    graphicsSettings();
    ImGui::SetWindowFontScale(1.22f);
    ImGui::TextUnformatted("PAUSED");
    ImGui::SetWindowFontScale(1.0f);
    ImGui::TextColored(teamCol, "#%d %s (%s)", drv.driverNumber, drv.driverName, team.name);
    if (phase == SessionPhase::Racing) {
        int lap = std::clamp(cars[selectedDriver].timing.completedLaps + 1, 1, raceLaps);
        ImGui::SameLine();
        ImGui::TextDisabled("|  Lap %d / %d", lap, raceLaps);
    }
    ImGui::Separator();
    ImGui::Spacing();

    int pausePitIdx = (pitAssistMode == PitAssistMode::Assisted) ? 0 : 1;
    ImGui::TextUnformatted("Pit Stop Control");
    ImGui::RadioButton("Assisted (Auto)##PausePit", &pausePitIdx, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Manual##PausePit", &pausePitIdx, 1);
    pitAssistMode = (pausePitIdx == 0) ? PitAssistMode::Assisted : PitAssistMode::Manual;

    int pauseCtrlIdx = static_cast<int>(gamepad.source);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("Controls##PauseCtrl", &pauseCtrlIdx,
                     "Controls: Auto (Both)\0Controls: Keyboard Only\0Controls: Gamepad / Wheel\0")) {
        gamepad.source = static_cast<GamepadState::InputSource>(pauseCtrlIdx);
    }

    int pauseEngIdx = static_cast<int>(cars[selectedDriver].engineMode);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("Engine##PauseEng", &pauseEngIdx, "Engine: Fuel Save (7)\0Engine: Normal (8)\0Engine: Push (9)\0")) {
        cars[selectedDriver].engineMode = static_cast<EngineMode>(pauseEngIdx);
    }
    int pauseDiffIdx = static_cast<int>(aiDifficulty);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("Difficulty##PauseDiff", &pauseDiffIdx, "AI: Rookie\0AI: Amateur\0AI: Professional\0AI: Legend\0")) {
        applyAiDifficulty(static_cast<AiDifficulty>(pauseDiffIdx));
    }
    int pauseDmgIdx = static_cast<int>(damageMode);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("Damage##PauseDmg", &pauseDmgIdx, "Damage: None\0Damage: Low\0Damage: Medium\0Damage: Ultra-Realistic\0")) {
        damageMode = static_cast<DamageMode>(pauseDmgIdx);
    }
    int pauseTlIdx = static_cast<int>(trackLimitsMode);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("TrackLimits##PauseTL", &pauseTlIdx, "Track Limits: None\0Track Limits: Softened (3x)\0Track Limits: Ultra-Realistic\0")) {
        trackLimitsMode = static_cast<TrackLimitsMode>(pauseTlIdx);
    }
    ImGui::Spacing();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.56f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.68f, 0.38f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.12f, 0.44f, 0.24f, 1.0f));
    if (ImGui::Button("RESUME (ESC)", ImVec2(-1, 38))) {
        setPauseMenuOpen(false);
    }
    ImGui::PopStyleColor(3);
    ImGui::BeginDisabled(!Replay::canStart());
    if (ImGui::Button("INSTANT REPLAY (F4)", ImVec2(-1, 34))) Replay::start();
    ImGui::EndDisabled();

    ImGui::Spacing();
    const char* restartLabel = phase == SessionPhase::Qualifying ? "RESTART QUALIFYING"
                             : phase == SessionPhase::Practice   ? "RESTART PRACTICE"
                                                                 : "RESTART RACE (LIGHTS OUT)";
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.42f, 0.08f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.52f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.60f, 0.32f, 0.06f, 1.0f));
    if (ImGui::Button(restartLabel, ImVec2(-1, 34))) {
        restartCurrentSession();
    }
    ImGui::PopStyleColor(3);

    if (phase == SessionPhase::Racing || phase == SessionPhase::Grid || phase == SessionPhase::Qualifying) {
        ImGui::Spacing();
        const char* retireLabel = phase == SessionPhase::Qualifying ? "RETIRE FROM QUALIFYING (DNF)"
                                                                    : "RETIRE FROM RACE (DNF)";
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.16f, 0.16f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.84f, 0.22f, 0.22f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.52f, 0.10f, 0.10f, 1.0f));
        if (ImGui::Button(retireLabel, ImVec2(-1, 32))) {
            retireCar(selectedDriver, "Retired");
        }
        ImGui::PopStyleColor(3);
    }

    ImGui::Spacing();
    if (ImGui::Button("RETURN TO STARTING MENU (F2)", ImVec2(-1, 32))) {
        enterMenu();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.12f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.16f, 0.16f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.42f, 0.08f, 0.08f, 1.0f));
    if (ImGui::Button("QUIT TO DESKTOP", ImVec2(-1, 28))) {
        glfwSetWindowShouldClose(myWindow.getWindow(), GL_TRUE);
    }
    ImGui::PopStyleColor(3);

    ImGui::End();
}

void renderRaceAlertsHud() {
    if (phase != SessionPhase::Racing && phase != SessionPhase::Practice) return;
    if (cameraTour) return;

    const auto size = ImGui::GetIO().DisplaySize;
    const CarState& car = cars[focusedCar];
    if (car.retired) return;

    float topY = (phase == SessionPhase::Racing) ? 84.0f : 16.0f;

    // 1. Prominent On-Screen Yellow Flag Banner + Ahead Caution Indicator
    if (!neutralised()) {
        size_t curSec = std::min(sectorAt(car.timing.splineT), yellowHold.size() - 1);
        bool inYellow = yellowHold[curSec] > 0.0f && !isPitting(car);
        size_t nextSec = (curSec + 1) % yellowHold.size();
        bool nextYellow = !inYellow && yellowHold[nextSec] > 0.0f && !isPitting(car);

        if (inYellow || nextYellow) {
            float pulse = 0.72f + 0.28f * std::sin(static_cast<float>(glfwGetTime()) * 8.5f);
            ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, topY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
            ImGui::SetNextWindowBgAlpha(inYellow ? 0.94f : 0.88f);
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 0.84f, 0.12f, pulse));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, inYellow ? 2.5f : 1.5f);
            if (ImGui::Begin("##YellowFlagBanner", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoFocusOnAppearing)) {
                if (inYellow) {
                    auto* draw = ImGui::GetWindowDrawList();
                    ImVec2 p = ImGui::GetCursorScreenPos();
                    draw->AddRectFilled(p, ImVec2(p.x + 22.0f, p.y + 18.0f),
                                        IM_COL32(255, 212, 24, static_cast<int>(255 * pulse)), 3.0f);
                    ImGui::Dummy(ImVec2(26.0f, 18.0f));
                    ImGui::SameLine();
                    ImGui::SetWindowFontScale(1.18f);
                    ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.16f, 1.0f),
                                       "YELLOW FLAG  —  SECTOR %zu  |  NO OVERTAKING", curSec + 1);
                    ImGui::SetWindowFontScale(1.0f);

                    const CarState* ahead = yellowCarAhead(car);
                    double gap = ahead ? forwardLapGap(car.timing.splineT, ahead->timing.splineT) * lapLength : NO_TIME;
                    if (ahead && gap < 68.0) {
                        int aheadIdx = static_cast<int>(ahead - cars.data());
                        ImGui::TextColored(ImVec4(0.96f, 0.94f, 0.82f, 1.0f),
                                           "AUTO CAUTION: Slowing & holding position behind %s (%.0f m)",
                                           CAR_SETUPS[aheadIdx].driverCode, gap);
                    } else {
                        ImGui::TextColored(ImVec4(0.92f, 0.92f, 0.86f, 1.0f),
                                           "AUTO CAUTION: Speed automatically limited in Sector %zu", curSec + 1);
                    }
                } else {
                    ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.25f, 1.0f),
                                       "CAUTION AHEAD: YELLOW FLAG IN SECTOR %zu  —  Prepare to slow, no overtaking",
                                       nextSec + 1);
                }
                topY += ImGui::GetWindowSize().y + 8.0f;
            }
            ImGui::End();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
        }
    }

    // 2. Assisted Pit Stop Status Banner (Approaching / Auto-Entering / Auto-Exiting)
    if (driveMode && pitAssistMode == PitAssistMode::Assisted) {
        glm::vec3 currentPos(car.pose[3]);
        bool pitLane = isInsidePitLane(currentPos);
        float pitApproachDist = lapLength > 0.0f
            ? static_cast<float>(forwardLapGap(car.timing.splineT, nearestSplineDistance({-138.0f, 0.0f, 40.0f}) / lapLength) * lapLength)
            : 9999.0f;
        bool approaching = car.boxRequested && !pitEntryClosed() && !pitLane &&
                           car.pitRoute == PitRoute::Racing && !car.pitStopActive && pitApproachDist < 175.0f;
        if (approaching || car.pitRoute != PitRoute::Racing || car.pitStopActive) {
            ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, topY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
            ImGui::SetNextWindowBgAlpha(0.90f);
            if (ImGui::Begin("##PitAssistBanner", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoFocusOnAppearing)) {
                const ImVec4 cyan(0.32f, 0.90f, 1.0f, 1.0f);
                const ImVec4 green(0.36f, 0.96f, 0.58f, 1.0f);
                if (car.pitStopActive) {
                    ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.22f, 1.0f),
                                       "PIT SERVICE ACTIVE  —  Fitting %s (%.1fs / %.1fs)",
                                       TIRE_COMPOUNDS[car.nextTireCompound].name,
                                       car.pitStopTimer, car.pitServiceDuration);
                } else if (car.pitRoute == PitRoute::Entering) {
                    ImGui::TextColored(cyan, "PIT ASSIST ACTIVE  —  Auto-steering & braking into Team Pit Box (80 km/h limit)");
                } else if (car.pitRoute == PitRoute::Leaving) {
                    ImGui::TextColored(green, "PIT ASSIST ACTIVE  —  Auto-piloting Pit Exit & Track Merge");
                } else {
                    ImGui::TextColored(cyan, "PIT ASSIST ARMED  —  Auto-slowing for Pit Entry (%.0f m)", pitApproachDist);
                }
            }
            ImGui::End();
        }
    }

    // 2b. Fast-Forward Limp-to-Pits Banner / Prompt when Damaged
    if (driveMode && (fastForwardToPit || canFastForwardToPit())) {
        ImGui::SetNextWindowPos(ImVec2(size.x * 0.5f, topY + 34.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.93f);
        ImGuiWindowFlags ffFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
        if (cursorDisabled && !pauseMenuOpen) ffFlags |= ImGuiWindowFlags_NoInputs;
        ImGui::PushStyleColor(ImGuiCol_Border,
                              fastForwardToPit ? ImVec4(0.32f, 0.90f, 1.0f, 0.95f) : ImVec4(1.0f, 0.56f, 0.18f, 0.95f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
        if (ImGui::Begin("##FastForwardPitBanner", nullptr, ffFlags)) {
            if (fastForwardToPit) {
                ImGui::TextColored(ImVec4(0.35f, 0.92f, 1.0f, 1.0f),
                                   ">> FAST-FORWARD TO PITS (8x)  —  Auto-limping to Pit Box for repairs <<");
                ImGui::SameLine();
                if (ImGui::SmallButton("Cancel [F3]")) setFastForwardToPit(false);
            } else {
                const char* dmgLabel = hasPuncture(car) ? "PUNCTURE (65 km/h limp)" : "CAR DAMAGED";
                ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.22f, 1.0f), "%s  —  ", dmgLabel);
                ImGui::SameLine(0.0f, 0.0f);
                if (ImGui::SmallButton("Fast-Forward Race to Pits (8x) [F3]")) {
                    setFastForwardToPit(true);
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }

    // 3. Interactive Pit Crew Strategy Suggestion Card (Accept / Refuse)
    if (pitSuggestion.active && driveMode) {
        const auto& comp = TIRE_COMPOUNDS[pitSuggestion.compound];
        ImVec4 compCol(comp.color.r, comp.color.g, comp.color.b, 1.0f);
        ImGui::SetNextWindowPos(ImVec2(14.0f, std::max(110.0f, size.y * 0.30f)), ImGuiCond_Always, ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(std::min(370.0f, size.x - 28.0f), 0.0f));
        ImGui::SetNextWindowBgAlpha(0.94f);
        ImGuiWindowFlags cardFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
        if (cursorDisabled && !pauseMenuOpen) cardFlags |= ImGuiWindowFlags_NoInputs;

        ImGui::PushStyleColor(ImGuiCol_Border, compCol);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
        if (ImGui::Begin("##PitCrewStrategyPrompt", nullptr, cardFlags)) {
            ImGui::TextColored(ImVec4(0.40f, 0.92f, 0.65f, 1.0f), "%s", pitSuggestion.headline.c_str());
            ImGui::Separator();

            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Recommended Tyres:");
            ImGui::SameLine();
            ImGui::ColorButton("##SugSwatch", compCol,
                               ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(14, 14));
            ImGui::SameLine();
            ImGui::TextColored(compCol, "%s", comp.name);

            ImGui::TextWrapped("%s", pitSuggestion.detail.c_str());
            float frac = glm::clamp(pitSuggestion.timer / 22.0f, 0.0f, 1.0f);
            char timerLabel[48];
            std::snprintf(timerLabel, sizeof(timerLabel), "Decision window: %.0fs", std::ceil(pitSuggestion.timer));
            ImGui::ProgressBar(frac, ImVec2(-1.0f, 6.0f), "");
            ImGui::TextDisabled("%s", timerLabel);

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.58f, 0.30f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.72f, 0.38f, 1.0f));
            if (ImGui::Button("ACCEPT — Box This Lap [Y]", ImVec2(182.0f, 28.0f))) {
                acceptPitSuggestion();
            }
            ImGui::PopStyleColor(2);
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.62f, 0.18f, 0.16f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.78f, 0.24f, 0.22f, 1.0f));
            if (ImGui::Button("REFUSE — Stay Out [6]", ImVec2(-1.0f, 28.0f))) {
                refusePitSuggestion();
            }
            ImGui::PopStyleColor(2);
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
}

void updateUiAudioFeedback() {
    static SessionPhase lastPhase = SessionPhase::Menu;
    static bool lastPause = false;
    static bool lastUiOpen = false;
    if (!ImGui::GetCurrentContext()) return;
    if (ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(0)) {
        RaceAudio::playUiClick(780.0f, 0.9f);
    } else if (lastPhase != phase) {
        RaceAudio::playUiClick(phase == SessionPhase::Menu ? 620.0f : 860.0f, 0.75f);
    } else if (lastPause != pauseMenuOpen) {
        RaceAudio::playUiClick(pauseMenuOpen ? 640.0f : 840.0f, 0.75f);
    } else if (lastUiOpen != showUI) {
        RaceAudio::playUiClick(showUI ? 800.0f : 660.0f, 0.65f);
    }
    lastPhase = phase;
    lastPause = pauseMenuOpen;
    lastUiOpen = showUI;
}

