#include "Game.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool monaco = argc > 1 && std::string(argv[1]) == "Circuit de Monaco";
    if (argc > 1) {
        const auto& catalog = circuitCatalog();
        auto it = std::find_if(catalog.begin(), catalog.end(),
            [&](const Circuit& circuit) { return circuit.name == argv[1]; });
        if (it == catalog.end()) return EXIT_FAILURE;
        selectedCircuit = static_cast<int>(it - catalog.begin());
        loadSceneCoords();
        buildPath();
        check(std::abs(lapLength - (monaco ? 3337.f : 5891.f)) < 2.f, "GP lap length");
        if (monaco) {
            glm::vec3 slope;
            check(hasElevation && samplePath(820.f, slope).y > 38.f, "Casino climb");
            CarState probe{};
            probe.renderPose = buildCarPose(lanePoint(1650.f, 0.f), 0.f, 0.f, 0.f);
            glm::vec3 eye, target;
            chaseDesired(probe, eye, target);
            check(eye.y < probe.renderPose[3].y + 5.f, "chase camera clears tunnel beams");
            for (float d = 0.f; d < lapLength; d += 2.f) {
                glm::vec3 position = lanePoint(d, 0.f);
                glm::vec3 normal = resolveStaticCollisions(probe, position, lanePoint(d + 1.f, 0.f) - position);
                if (glm::length(normal) > 0.f) {
                    check(false, "Monaco centreline must stay clear of walls");
                    break;
                }
            }
        }
        const auto count = coords.waypoints.size();
        selectedCircuit = 0;
        loadSceneCoords();
        buildPath();
        check(std::abs(lapLength - 5793.0f) < 2.0f, "switch back to Monza");
        selectedCircuit = static_cast<int>(it - catalog.begin());
        loadSceneCoords();
        check(count == coords.waypoints.size(), "switching circuits replaces waypoints");
    }
    loadSceneCoords();
    buildPath();
    initDrsZone();

    // -------------------------------------------------------------------------
    // 1. Full 8-lap 20-car Grand Prix simulation (Dynamic Monza Weather)
    //    Verify safe EA-F1 style racecraft: no pileup DNFs, no red-flag loops.
    // -------------------------------------------------------------------------
    std::iota(raceGridOrder.begin(), raceGridOrder.end(), 0);
    control = {};
    cars = {};
    raceLaps = 8;
    raceTime = 0.0;
    winnerTime = NO_TIME;
    finishTimes.fill(NO_TIME);
    crossTimes.fill(NO_TIME);
    yellowHold.fill(0.0f);
    weather = WeatherDirector{};
    weather.dynamic = true;
    forecast = weather.forecast();
    carsMoving = true;
    driveMode = false;
    selectedDriver = 0;
    focusedCar = 0;
    initCars();
    float startFuel = startingFuelForSession(SessionPhase::Racing, raceLaps);
    for (int i = 0; i < CAR_COUNT; ++i) {
        cars[i].fuelKg = startFuel;
        cars[i].initialFuelKg = startFuel;
        cars[i].speed = 0.0f;
        cars[i].timing.trackSpeed = 0.0;
        cars[i].gear = 1;
        cars[i].rpm = ENGINE_IDLE_RPM;
        aiReactionDelay[i] = 0.20f + 0.01f * i;
        syncCarRenderState(cars[i]);
    }
    phase = SessionPhase::Racing;

    int redFlagCount = 0;
    int safetyCarCount = 0;
    ControlFlag prevFlag = ControlFlag::Green;
    // Simulate up to 900 seconds (15 minutes, plenty for 8 Monza laps even with rain & pit stops).
    int maxSteps = static_cast<int>((argc > 1 ? 1200.0f : 900.0f) / FIXED_DT);
    for (int step = 0; step < maxSteps && !std::isfinite(winnerTime); ++step) {
        snapshotCars();
        updateTrackWetness(FIXED_DT);
        updateCars(FIXED_DT);
        crossTimes.fill(NO_TIME);
        updateRaceTiming(FIXED_DT);
        updateRaceRules(FIXED_DT);
        updateRaceControl(FIXED_DT);
        if (control.flag != prevFlag) {
            if (control.flag == ControlFlag::Red) ++redFlagCount;
            if (control.flag == ControlFlag::SafetyCar) ++safetyCarCount;
            prevFlag = control.flag;
        }
        for (int i = 0; i < CAR_COUNT; ++i) {
            if (!cars[i].retired && cars[i].timing.completedLaps >= raceLaps) {
                winnerTime = std::min(winnerTime, crossTimes[i]);
            }
        }
    }

    int retiredCount = 0;
    float maxFloorDamage = 0.0f;
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (cars[i].retired) ++retiredCount;
        maxFloorDamage = std::max(maxFloorDamage, cars[i].floorDamage);
    }
    std::printf("8-lap 20-car dynamic weather race: winnerTime=%.1fs, DNFs=%d, RedFlags=%d, SCs=%d, maxFloorDmg=%.2f\n",
                winnerTime, retiredCount, redFlagCount, safetyCarCount, maxFloorDamage);
    check(std::isfinite(winnerTime), "full 20-car race completed to chequered flag");
    check(retiredCount == 0, "no chaotic AI pileup DNFs in standard 20-car race");
    check(redFlagCount == 0, "no chaotic red flags in standard 20-car race");

    // -------------------------------------------------------------------------
    // 2. Retired car isolation: a retired car must never trigger yellow/VSC/SC.
    // -------------------------------------------------------------------------
    control = {};
    yellowHold.fill(0.0f);
    retireCar(5, "Mechanical");
    for (int t = 0; t < 600; ++t) {
        snapshotCars();
        updateCars(FIXED_DT);
        updateRaceTiming(FIXED_DT);
        updateRaceRules(FIXED_DT);
        updateRaceControl(FIXED_DT);
    }
    check(control.incidentTime[5] == 0.0f && control.flag == ControlFlag::Green,
          "retired car must not trigger yellow flag or VSC/Safety Car");

    // -------------------------------------------------------------------------
    // 3. Red Flag Race Restart: cars repaired & fitted with fresh preheated tyres.
    // -------------------------------------------------------------------------
    cars[0].frontWingDamage = 0.90f;
    cars[0].floorDamage = 0.65f;
    cars[0].tires[1].carcassDamage = 1.0f; // Puncture
    cars[0].tires[0].wear = 0.85f;
    cars[0].rules.battery = 0.25f;
    weather = WeatherDirector{};
    weather.dynamic = false;
    weather.rain = 0.28f;
    weather.wetness = 0.22f; // Damp / rainy restart -> should fit fresh Intermediates!
    forecast = weather.forecast();
    phase = SessionPhase::Racing;
    restartSuspendedRace();

    check(phase == SessionPhase::Grid, "suspended race transitions to Grid for standing restart");
    check(cars[0].frontWingDamage == 0.0f && cars[0].floorDamage == 0.0f,
          "garage repairs clear front wing and floor damage on restart");
    check(!hasPuncture(cars[0]) && averageTireWear(cars[0]) == 0.0f,
          "garage fits fresh un-punctured zero-wear tyres on restart");
    check(cars[0].tireCompound == 3, "damp restart fits fresh Intermediate tyres");
    check(cars[0].rules.battery == 1.0f, "garage recharges ERS battery for restart");
    check(cars[5].retired, "previously retired DNF car stays retired");

    // -------------------------------------------------------------------------
    // 4. Yellow Flag Auto-Slowdown & No-Overtake Protection for Player.
    // -------------------------------------------------------------------------
    control = {};
    weather = WeatherDirector{};
    weather.dynamic = false;
    weather.rain = 0.0f;
    weather.wetness = 0.0f;
    forecast = weather.forecast();
    initCars();
    phase = SessionPhase::Racing;
    raceTime = 30.0;
    aiReactionDelay.fill(0.0f);
    winnerTime = NO_TIME;
    carsMoving = true;
    selectedDriver = 0;
    focusedCar = 0;
    driveMode = true;

    // Place the player on a straight at 82 m/s and the AI 42 m ahead at 52 m/s under yellow.
    auto placeOnStraight = [](int idx, float dist, float spd, bool manualCtrl) {
        CarState& c = cars[idx];
        glm::vec3 fwd;
        glm::vec3 p = lanePoint(dist, 0.0f, &fwd);
        c.manual = manualCtrl;
        c.distance = dist;
        c.yaw = std::atan2(-fwd.z, fwd.x);
        c.pose = buildCarPose(p, c.yaw, 0.0f, 0.0f);
        c.speed = spd;
        c.velocity = fwd * spd;
        c.gear = gearForSpeed(spd);
        c.rpm = wheelRpmForSpeed(spd, c.gear);
        c.fuelKg = 25.0f;
        fitTires(c, 1, true);
        c.timing.splineT = dist / lapLength;
        c.timing.completedLaps = 1;
        c.timing.trackSpeed = spd;
        c.timing.continuousStep = true;
        syncCarRenderState(c);
    };
    for (int i = 2; i < CAR_COUNT; ++i) placeOnStraight(i, (monaco ? 1000.0f : 2000.0f) + i * 25.0f, 60.0f, false);
    const float straightStart = monaco ? 2168.f : (argc > 1 ? 1220.0f : 400.0f);
    placeOnStraight(0, straightStart, 82.0f, true);
    placeOnStraight(1, straightStart + 42.0f, 52.0f, false);

    std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
    pressedKeys[GLFW_KEY_W] = GL_TRUE; // Player holds full throttle through yellow sector!
    for (int step = 0; step < 360; ++step) { // 3 seconds under continuous Sector 1 Yellow Flag
        yellowHold[sectorAt(cars[0].timing.splineT)] = 2.0f;
        snapshotCars();
        updateManualCar(cars[0], FIXED_DT);
        // Advance car 1 steadily at 52 m/s along spline
        cars[1].distance += 52.0f * FIXED_DT;
        glm::vec3 f1;
        glm::vec3 p1 = lanePoint(cars[1].distance, 0.0f, &f1);
        cars[1].yaw = std::atan2(-f1.z, f1.x);
        cars[1].pose = buildCarPose(p1, cars[1].yaw, 0.0f, 0.0f);
        updateRaceTiming(FIXED_DT);
        updateRaceRules(FIXED_DT);
    }
    check(cars[0].speed < 68.0f, "player car automatically slowed down in yellow flag sector");
    check(cars[0].timing.raceProgress() < cars[1].timing.raceProgress(),
          "player car automatically held position behind car ahead in yellow sector");
    check(cars[0].rules.penaltyPending == 0.0f && cars[0].rules.lastPenalty == RacePenalty::None,
          "no yellow-pass penalty incurred thanks to automatic caution slowdown");

    // -------------------------------------------------------------------------
    // 5. Smart Pit Crew Suggestions (25% Rain -> Inters, Heavy -> Wets, Dry -> Slicks, Accept/Refuse).
    // -------------------------------------------------------------------------
    pitSuggestion = {};
    raceLaps = 10;
    cars[0].timing.completedLaps = 3; // 7 laps remaining -> dry slick recommendation should be Medium (1)
    cars[0].boxRequested = false;
    fitTires(cars[0], 0, true); // Currently on Softs

    // 25% rain coming in -> crew suggests Intermediates (3)
    weather.rain = 0.25f;
    weather.wetness = 0.12f;
    forecast[0].meanRain = 0.25f;
    forecast[0].endWetness = 0.20f;
    updatePlayerPitStrategy(1.0f);
    check(pitSuggestion.active && pitSuggestion.compound == 3 &&
          pitSuggestion.reason == PitSuggestionReason::LightRainInters,
          "25% rain triggers pit crew suggestion for Intermediates");

    // Refuse the suggestion -> clears active prompt and respects refusal on immediate re-check
    refusePitSuggestion();
    check(!pitSuggestion.active && !cars[0].boxRequested, "refusing pit suggestion keeps boxRequested false");
    updatePlayerPitStrategy(1.0f);
    check(!pitSuggestion.active, "refused suggestion does not immediately re-nag on the same lap");

    // Escalate to Heavy Rain (85% rain, 65% standing water) -> urgent override suggests Full Wets (4)
    weather.rain = 0.85f;
    weather.wetness = 0.65f;
    forecast[0].meanRain = 0.85f;
    forecast[0].endWetness = 0.72f;
    updatePlayerPitStrategy(1.0f);
    check(pitSuggestion.active && pitSuggestion.compound == 4 &&
          pitSuggestion.reason == PitSuggestionReason::HeavyRainWets,
          "heavy rain escalates pit crew suggestion to Full Wets");

    // Accept the suggestion -> selects Wet (4) and arms boxRequested!
    acceptPitSuggestion();
    check(!pitSuggestion.active && cars[0].boxRequested && cars[0].nextTireCompound == 4,
          "accepting pit suggestion arms boxRequested and selects suggested compound");

    // Track dries out while on Inters -> suggests Medium (1) for 6 laps left, or Soft (0) for 3 laps left!
    cars[0].boxRequested = false;
    fitTires(cars[0], 3, true); // On Inters
    weather.rain = 0.0f;
    weather.wetness = 0.04f;
    forecast[0].meanRain = 0.0f;
    forecast[0].endWetness = 0.02f;
    pitSuggestion = {};
    cars[0].timing.completedLaps = 3; // 7 laps left (6 after stop) -> Medium (1)
    updatePlayerPitStrategy(1.0f);
    check(pitSuggestion.active && pitSuggestion.compound == 1 &&
          pitSuggestion.reason == PitSuggestionReason::DryingSlicks,
          "drying track with 7 laps left suggests Medium slicks");

    pitSuggestion = {};
    cars[0].timing.completedLaps = 6; // 4 laps left (3 after stop) -> Soft (0)
    updatePlayerPitStrategy(1.0f);
    check(pitSuggestion.active && pitSuggestion.compound == 0,
          "drying track with 4 laps left suggests Soft sprint slicks");

    // -------------------------------------------------------------------------
    // 6. Assisted Pit Stop Entry, Service & Exit (Auto Slowdown, Zero Penalties, Auto Rejoin).
    // -------------------------------------------------------------------------
    pitAssistMode = PitAssistMode::Assisted;
    control = {};
    yellowHold.fill(0.0f);
    for (int i = 1; i < CAR_COUNT; ++i) placeOnStraight(i, 2500.0f + i * 25.0f, 60.0f, false);

    // Place player 150m before pit entry on main straight at 84 m/s (~302 km/h) with boxRequested = true!
    float entrySplineDist = nearestSplineDistance({-138.0f, 0.0f, 40.0f});
    float startApproachDist = wrapSplineDistance(entrySplineDist - (argc > 1 ? 40.0f : 150.0f));
    placeOnStraight(0, startApproachDist, 84.0f, true);
    fitTires(cars[0], 0, true);
    cars[0].nextTireCompound = 1; // Fitting Mediums
    cars[0].explicitPitTyres = true;
    cars[0].boxRequested = true;
    cars[0].rules.penaltyPending = 0.0f;
    cars[0].pitStopsCompleted = 0;

    pressedKeys[GLFW_KEY_W] = GL_TRUE; // Even holding W, Pit Assist should slow down, pit, and exit cleanly!
    bool sawEntering = false;
    bool sawServicing = false;
    bool sawLeaving = false;
    for (int step = 0; step < 3600; ++step) { // Up to 30s for full entry + 2.8s stop + exit merge
        snapshotCars();
        updateManualCar(cars[0], FIXED_DT);
        updateRaceTiming(FIXED_DT);
        updateRaceRules(FIXED_DT);
        if (cars[0].pitRoute == PitRoute::Entering) sawEntering = true;
        if (cars[0].pitStopActive) sawServicing = true;
        if (cars[0].pitRoute == PitRoute::Leaving) sawLeaving = true;
        if (sawLeaving && cars[0].pitRoute == PitRoute::Racing) break;
    }
    check(sawEntering && sawServicing && sawLeaving,
          "assisted pit stop executed auto-entry, box service, and auto-exit");
    check(cars[0].pitStopsCompleted == 1 && cars[0].tireCompound == 1,
          "assisted pit stop fitted requested Medium compound");
    check(cars[0].pitRoute == PitRoute::Racing && cars[0].speed > 20.0f,
          "assisted pit exit merged back onto track and restored manual racing state");
    check(cars[0].rules.penaltyPending == 0.0f,
          "assisted pit entry/exit incurred zero pit-speeding penalties");

    // -------------------------------------------------------------------------
    // 7. Pit-teleport lap-skip exploit is blocked during Races.
    // -------------------------------------------------------------------------
    phase = SessionPhase::Racing;
    placeOnStraight(0, 300.0f, 70.0f, true);
    int lapsBeforeTeleport = cars[0].timing.completedLaps;
    startPitStop(0, true);
    check(!cars[0].pitStopActive && cars[0].timing.completedLaps == lapsBeforeTeleport,
          "teleporting to pit box is blocked during a race");

    // -------------------------------------------------------------------------
    // 8. Damage Realism levels (Off / Low / Medium / UltraRealistic).
    // -------------------------------------------------------------------------
    auto runImpactTest = [&](DamageMode mode, float& outWing, float& outFloor, float& outCarcass) {
        damageMode = mode;
        CarState& a = cars[0];
        CarState& b = cars[1];
        a.frontWingDamage = a.floorDamage = 0.0f;
        fitTires(a, 1, true);
        a.pose = buildCarPose({0, 0, 0}, 0, 0, 0);
        b.pose = buildCarPose({3.8f, 0, 0}, 0, 0, 0);
        a.velocity = {45.0f, 0, 0};
        b.speed = 10.0f;
        b.yaw = 0.0f;
        glm::vec3 pos(0.0f), fwd(1.0f, 0.0f, 0.0f);
        resolveCarCollisions(a, pos, fwd, FIXED_DT);
        outWing = a.frontWingDamage;
        outFloor = a.floorDamage;
        outCarcass = std::max(a.tires[0].carcassDamage, a.tires[1].carcassDamage);
    };
    float wOff, fOff, cOff, wLow, fLow, cLow, wMed, fMed, cMed, wUlt, fUlt, cUlt;
    runImpactTest(DamageMode::Off, wOff, fOff, cOff);
    runImpactTest(DamageMode::Low, wLow, fLow, cLow);
    runImpactTest(DamageMode::Medium, wMed, fMed, cMed);
    runImpactTest(DamageMode::UltraRealistic, wUlt, fUlt, cUlt);
    damageMode = DamageMode::UltraRealistic;
    check(wOff == 0.0f && fOff == 0.0f && cOff == 0.0f, "DamageMode::Off prevents all collision damage");
    check(wLow > 0.0f && wLow < wMed && cLow < 1.0f, "DamageMode::Low scales damage down and prevents punctures");
    check(wMed > wLow && wMed < wUlt, "DamageMode::Medium sits cleanly between Low and UltraRealistic");
    check(wUlt >= 0.99f, "DamageMode::UltraRealistic delivers full collision damage");

    // -------------------------------------------------------------------------
    // 9. Fast-Forward Auto-Limp to Pits when Damaged.
    // -------------------------------------------------------------------------
    control = {};
    yellowHold.fill(0.0f);
    pitAssistMode = PitAssistMode::Assisted;
    driveMode = true;
    pauseMenuOpen = false;
    carsMoving = true;
    winnerTime = NO_TIME;
    phase = SessionPhase::Racing;
    for (int i = 1; i < CAR_COUNT; ++i) placeOnStraight(i, 2200.0f + i * 25.0f, 60.0f, false);

    float limpStartDist = wrapSplineDistance(entrySplineDist - 260.0f);
    placeOnStraight(0, limpStartDist, 18.0f, true);
    fitTires(cars[0], 1, true);
    cars[0].pitStopCooldown = 0.0f;
    cars[0].frontWingDamage = 0.0f;
    cars[0].floorDamage = 0.0f;
    check(!canFastForwardToPit(), "healthy car cannot engage fast-forward to pits");

    cars[0].tires[0].carcassDamage = 1.0f; // Puncture!
    cars[0].frontWingDamage = 0.8f;
    check(canFastForwardToPit(), "punctured/damaged car can engage fast-forward to pits");
    setFastForwardToPit(true);
    check(fastForwardToPit && cars[0].boxRequested && !cars[0].manual,
          "fast-forward to pits arms box request and engages auto-limp");

    bool reachedBox = false;
    for (int step = 0; step < 3600; ++step) {
        sessionTick();
        if (cars[0].pitStopActive) {
            reachedBox = true;
            break;
        }
    }
    check(reachedBox, "fast-forward auto-limp drove damaged car cleanly into its pit box");
    check(!fastForwardToPit && cars[0].manual,
          "fast-forward automatically stops and restores manual control at pit box");

    // -------------------------------------------------------------------------
    // 10. Session restart resets weather radio and pit strategy evaluation state.
    // -------------------------------------------------------------------------
    {
        auto containsWeatherAlert = [&]() {
            auto isWeatherText = [](const std::string& msg) {
                return msg.find("Clear weather ahead") != std::string::npos ||
                       msg.find("Light rain starting") != std::string::npos ||
                       msg.find("Rain intensifying") != std::string::npos ||
                       msg.find("Track drying") != std::string::npos ||
                       msg.find("Crossover update") != std::string::npos;
            };
            if (isWeatherText(radioChannel.transmission)) return true;
            for (const std::string& entry : radioChannel.history) {
                if (isWeatherText(entry)) return true;
            }
            return false;
        };

        // Run a wet session so weather radio and pit strategy state become populated.
        dynamicWeatherStart = false;
        startSession(true, true);
        carsMoving = true;
        weather.dynamic = false;
        weather.manualPhase = WeatherPhase::Heavy;
        weather.rain = 0.95f;
        weather.wetness = 0.85f;
        updateTrackWetness(1.1f);
        updatePlayerPitStrategy(FIXED_DT);
        check(weatherRadio.previousPhase == WeatherPhase::Heavy,
              "wet session updates weather radio state");
        check(pitSuggestion.evalTimer > 0.0f,
              "pit strategy sets evaluation timer during session");

        // Restart into a dry session: must not fire a spurious weather-change radio alert.
        startSession(true, true);
        check(pitSuggestion.evalTimer == 0.0f,
              "startSession resets pit strategy evaluation timer");
        updateTrackWetness(FIXED_DT);
        updateTrackWetness(1.1f);
        for (int i = 0; i < 6; ++i) radioChannel.update(0.5, false);
        check(!containsWeatherAlert(),
              "restarting dry after a wet session must not queue a weather-change message");

        // Repeat the same check across startQualifyingRound.
        weather.dynamic = false;
        weather.manualPhase = WeatherPhase::Heavy;
        weather.rain = 0.95f;
        weather.wetness = 0.85f;
        updateTrackWetness(1.1f);
        updatePlayerPitStrategy(FIXED_DT);
        qualiActive.fill(true);
        startQualifyingRound(1);
        check(pitSuggestion.evalTimer == 0.0f,
              "startQualifyingRound resets pit strategy evaluation timer");
        updateTrackWetness(FIXED_DT);
        updateTrackWetness(1.1f);
        for (int i = 0; i < 6; ++i) radioChannel.update(0.5, false);
        check(!containsWeatherAlert(),
              "starting a dry qualifying round after wet weather must not queue a weather-change message");
    }

    if (failures == 0) {
        std::printf("All race experience & strategy tests passed!\n");
        return 0;
    }
    return 1;
}
