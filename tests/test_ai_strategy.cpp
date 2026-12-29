#include "Game.hpp"
#include <cstdlib>
#include <iostream>

static void check(bool result, const char* message) {
    if (!result) { std::cerr << message << '\n'; std::exit(1); }
}

static void setupDuel(int circuit, float start, float speed, float gap, float separation) {
    selectedCircuit = circuit;
    loadSceneCoords();
    buildPath();
    cars = {};
    initCars();
    control = {};
    control.flag = ControlFlag::Green;
    phase = SessionPhase::Racing;
    carsMoving = true;
    raceTime = 80;
    raceLaps = 10;
    winnerTime = NO_TIME;
    for (int i = 0; i < CAR_COUNT; ++i) {
        auto& car = cars[i];
        car.retired = i >= 2;
        if (car.retired) continue;
        car.manual = false;
        car.distance = start + i * gap;
        car.aiLane = (i ? .5f : -.5f) * separation;
        car.speed = speed;
        car.fuelKg = 20;
        car.timing.completedLaps = 2;
        car.strategy.nextMistakeCheck = 1000;
        car.timing.splineT = car.distance / lapLength;
    }
    updateCars(0);
}

static void advanceDuel() {
    updateCars(FIXED_DT);
    for (int i = 0; i < 2; ++i) cars[i].timing.splineT = cars[i].distance / lapLength;
    raceTime += FIXED_DT;
}

static void testWheelToWheel() {
    // Rettifilo changes direction twice. The Grand Hotel hairpin has a
    // sustained tight radius. Start level, then half a car ahead and behind.
    for (int circuit : {0, 2}) {
        for (float gap : {0.f, 2.f, -2.f}) {
            setupDuel(circuit, circuit ? 1218.f : 505.f, circuit ? 27.f : 80.f, gap, 3.8f);
            const float exit = circuit ? 1300.f : 690.f;
            int alongside = 0;
            for (int tick = 0; tick < 1500 && cars[0].distance < exit; ++tick) {
                advanceDuel();
                for (int i = 0; i < 2; ++i) {
                    check(std::abs(cars[i].laneNudge) < .001f, "contact during two-wide turn");
                    check(std::abs(cars[i].aiLane) <= trackHalfWidth - 1.5f, "forced off track");
                }
                if (std::abs(cars[1].distance - cars[0].distance) < 5.f) {
                    ++alongside;
                    check(cars[1].aiLane - cars[0].aiLane > 2.95f, "squeezed rival at apex");
                }
            }
            check(alongside > 100 && cars[0].distance >= exit, "duel failed to progress");
        }
    }

    // A player holds the outside around the hairpin, then tightens the line.
    setupDuel(2, 1246.f, 19.f, 0.f, 4.f);
    auto& player = cars[1];
    player.manual = true;
    for (int tick = 0; tick < 180; ++tick) {
        const float lane = 2.f - std::min(1.f, tick / 120.f);
        glm::vec3 forward;
        player.distance = cars[0].distance;
        player.timing.splineT = player.distance / lapLength;
        player.pose[3] = glm::vec4(lanePoint(player.distance, lane, &forward), 1.f);
        player.velocity = cars[0].speed * forward;
        advanceDuel();
        check(lane - cars[0].aiLane > 2.95f, "AI cut across player at hairpin");
    }

    setupDuel(0, 150.f, 65.f, 17.f, 0.f);
    cars[0].speed = 77.f;
    cars[0].cruiseSpeed = 85.f;
    cars[1].cruiseSpeed = 65.f;
    for (int tick = 0; tick < 360; ++tick) {
        advanceDuel();
        check(std::abs(cars[0].laneNudge) < .001f, "contact on straight pass");
    }
    check(cars[0].distance > cars[1].distance + 6.f, "faster car unable to complete clear pass");

    setupDuel(0, 551.f, 75.f, 12.f, 0.f);
    auto& defender = cars[1];
    defender.defendTarget = 0;
    defender.defendTimer = 2.f;
    defender.defendLane = 2.75f;
    defender.laneVelocity = 1.8f;
    advanceDuel();
    check(defender.brakeTelemetry > 0.f && std::abs(defender.aiLane) < .001f,
          "defender moved across attacker under braking");
    check(cars[0].overtakeTimer == 0.f, "started late dive at chicane entry");
}

int main() {
    loadSceneCoords();
    buildPath();
    initCars();
    phase = SessionPhase::Racing;
    raceLaps = 10;
    raceTime = 80;
    winnerTime = NO_TIME;
    finishTimes.fill(NO_TIME);
    auto& car = cars[0];
    auto& rival = cars[2];
    car.timing.completedLaps = rival.timing.completedLaps = 3;
    car.timing.splineT = .97;
    rival.timing.splineT = .97 + 20/lapLength;
    car.timing.trackSpeed = rival.timing.trackSpeed = 30;
    for (auto& t : car.tires) t.wear = .6f;
    for (auto& t : rival.tires) t.wear = .55f;
    check(decideAiStop(0).call == PitCall::Undercut, "missed undercut window");
    auto& traffic = cars[4].timing;
    traffic.completedLaps = 3;
    traffic.splineT = car.timing.splineT - 9.5 * 30 / lapLength;
    check(decideAiStop(0).call == PitCall::StayOut, "undercut into rejoin traffic");
    traffic.completedLaps = 0;
    cars[1].pitRoute = PitRoute::Entering;
    check(decideAiStop(0).call == PitCall::StayOut, "elective double stack");
    cars[1].pitRoute = PitRoute::Racing;
    rival.pitRoute = PitRoute::Entering;
    check(!commitAiPitCall(0) && car.strategy.overcutBoxLap == 4, "overcut not scheduled");
    rival.pitRoute = PitRoute::Racing;
    check(!commitAiPitCall(0), "changed the overcut call in the same entry");
    car.timing.completedLaps = 4;
    check(decideAiStop(0).call == PitCall::EndOvercut && commitAiPitCall(0), "missed return lap");

    car.timing.completedLaps = 5;
    forecast.front().endWetness = .42f;
    auto wetCall = decideAiStop(0);
    check(wetCall.call == PitCall::Weather && wetCall.compound == 3, "forecast crossover");
    weather.wetness = .85f;
    forecast.front().endWetness = .1f;
    check(decideAiStop(0).compound == 4, "remaining standing water");
    car.tireCompound = 4;
    weather.wetness = forecast.front().endWetness = .57f;
    check(decideAiStop(0).call == PitCall::StayOut, "wet crossover oscillation");
    weather.wetness = forecast.front().endWetness = .02f;
    check(decideAiStop(0).compound < 3, "drying track slick crossover");
    car.timing.completedLaps = raceLaps-1;
    check(decideAiStop(0).call == PitCall::StayOut, "elective stop at chequered flag");
    car.boxRequested = true;
    car.nextTireCompound = 2;
    check(commitAiPitCall(0) && car.nextTireCompound == 2, "lost explicit pit selection");

    car.boxRequested = false;
    control.blue[0] = true;
    car.overtakeTimer = car.defendTimer = 2;
    car.strategy.recoveryTime = 1;
    carsMoving = true;
    updateCars(FIXED_DT);
    check(car.overtakeTimer == 0 && car.defendTimer == 0 && car.strategy.recoveryTime == 0,
          "backmarker continued fighting");
    // Place the AI in a real spline corner. Fix the sample so both the
    // recovery and its cooldown are exercised without a probabilistic test.
    control.blue[0] = false;
    for (float d = 0; d < lapLength; d += 2) {
        if (std::abs(pathCurvature(d,6)) >= .012f) { car.distance = d; break; }
    }
    car.speed = 28;
    car.strategy.randomState = 8;
    car.strategy.nextMistakeCheck = 0;
    updateCars(FIXED_DT);
    check(car.strategy.recoveryTime > 1.7f && car.strategy.nextMistakeCheck >= raceTime+75,
          "corner mistake did not start or set cooldown");
    for (int step=0; step<225; ++step) {
        raceTime += FIXED_DT;
        updateCars(FIXED_DT);
    }
    check(car.strategy.recoveryTime == 0, "AI did not recover from mistake");

    // Mandatory pit stop rule in a 5-lap dry race + Black Flag DSQ if skipped.
    raceLaps = 5;
    weather.wetness = weather.rain = 0.0f;
    forecast.front().endWetness = forecast.front().meanRain = 0.0f;
    for (int i = 0; i < CAR_COUNT; ++i) {
        cars[i].pitStopsCompleted = 0;
        cars[i].pitRoute = PitRoute::Racing;
        cars[i].pitStopActive = false;
        cars[i].disqualified = false;
        cars[i].retired = false;
        fitTires(cars[i], 1, true);
    }
    cars[0].timing.completedLaps = 3; // End of lap 4 (remaining == 1, last pit chance before final lap)
    auto mandCall = decideAiStop(0);
    check(mandCall.call == PitCall::Mandatory && mandCall.compound != cars[0].tireCompound,
          "AI must pit on final pit window for mandatory tyre change");
    cars[0].pitStopsCompleted = 1;
    check(decideAiStop(0).call == PitCall::StayOut,
          "AI stays out once mandatory pit stop is already completed");

    // Finishing with 0 pit stops marks DSQ and sorts below classified finishers.
    finishTimes.fill(NO_TIME);
    cars[0].timing.completedLaps = 5;
    cars[0].pitStopsCompleted = 0;
    cars[0].disqualified = true;
    finishTimes[0] = 400.0;
    cars[1].timing.completedLaps = 5;
    cars[1].pitStopsCompleted = 1;
    finishTimes[1] = 415.0;
    auto cls = finalClassification();
    check(cls.front() == 1 && cls.back() == 0, "DSQ driver without mandatory pit stop ranks at the bottom");

    // Engine/ERS mode AI strategy & hysteresis.
    phase = SessionPhase::Qualifying;
    cars[0].fuelKg = QUALI_FUEL_KG;
    check(chooseAiEngineMode(cars[0], false) == EngineMode::Push, "qualifying uses Push mode");

    phase = SessionPhase::Racing;
    raceLaps = 10;
    control.flag = ControlFlag::Green;
    cars[0].timing.completedLaps = 5;
    cars[0].timing.splineT = 0.0; // 5 laps remaining
    cars[0].fuelPerLapEstimate = FUEL_KG_PER_LAP;
    cars[0].engineMode = EngineMode::Normal;
    cars[0].strategy.pushUntilLap = -100;
    cars[0].strategy.modeHold = 0.0f;

    cars[0].fuelKg = 5.15f * FUEL_KG_PER_LAP; // thin margin (+0.15 laps)
    check(chooseAiEngineMode(cars[0], true) == EngineMode::Save,
          "thin fuel margin forces Save even when fighting");

    cars[0].fuelKg = 6.2f * FUEL_KG_PER_LAP; // +1.2 laps margin
    check(chooseAiEngineMode(cars[0], false) == EngineMode::Normal,
          "cruising with healthy margin uses Normal");
    check(chooseAiEngineMode(cars[0], true) == EngineMode::Push,
          "fighting with healthy margin uses Push");
    cars[0].strategy.pushUntilLap = 6;
    check(chooseAiEngineMode(cars[0], false) == EngineMode::Push,
          "undercut/overcut push window engages Push");
    cars[0].strategy.pushUntilLap = -100;
    control.flag = ControlFlag::SafetyCar;
    check(chooseAiEngineMode(cars[0], true) == EngineMode::Save,
          "Safety Car neutralisation banks fuel in Save mode");
    control.flag = ControlFlag::Green;

    // AI racecraft: difficulty presets, explicit defending & giving space side-by-side.
    applyAiDifficulty(AiDifficulty::Rookie);
    check(aiDifficulty == AiDifficulty::Rookie && aiPace < 0.95f, "Rookie difficulty reduces AI pace");
    applyAiDifficulty(AiDifficulty::Legend);
    check(aiDifficulty == AiDifficulty::Legend && aiPace > 1.0f, "Legend difficulty raises AI pace");

    // Find a straight leading into a corner (< 180m ahead) for explicit defending test.
    float defendDist = 300.0f;
    for (float d = 0.0f; d < lapLength; d += 5.0f) {
        if (std::abs(pathCurvature(d, 6.0f)) < 0.004f &&
            std::abs(pathCurvature(d + 20.0f, 12.0f)) < 0.005f &&
            std::abs(pathCurvature(d + 110.0f, 6.0f)) > 0.011f) {
            defendDist = d;
            break;
        }
    }
    initCars();
    raceTime = 60.0; // past lap-1 restraint
    control.restartTime = 0.0;
    carsMoving = true;
    for (int i = 0; i < CAR_COUNT; ++i) {
        cars[i].distance = wrapSplineDistance(defendDist + 500.0f + i * 25.0f);
        cars[i].timing.completedLaps = 2;
        cars[i].fuelKg = 20.0f;
        cars[i].speed = 65.0f;
    }
    cars[0].distance = defendDist;
    cars[0].aiLane = 0.0f;
    cars[0].speed = 62.0f;
    cars[0].timing.completedLaps = 2;
    cars[0].defendTimer = 0.0f;
    cars[0].defendCooldown = 0.0f;
    cars[1].distance = wrapSplineDistance(defendDist - 14.0f);
    cars[1].aiLane = 0.5f;
    cars[1].speed = 74.0f;
    cars[1].timing.completedLaps = 2;
    cars[1].rules.drsActive = true;
    updateCars(FIXED_DT);
    check(cars[0].defendTimer > 0.0f && cars[0].defendTarget == 1,
          "Legend AI explicitly defends on straight against faster attacker");

    // Side-by-side space check: car 2 right next to car 3 must make car 2 leave space.
    cars[2].distance = wrapSplineDistance(defendDist + 200.0f);
    cars[2].aiLane = 0.6f;
    cars[2].laneVelocity = 0.0f;
    cars[2].speed = 65.0f;
    cars[3].distance = wrapSplineDistance(defendDist + 200.5f);
    cars[3].aiLane = -1.2f; // 1.8m lateral separation -> too tight, cars must open space
    cars[3].laneVelocity = 0.0f;
    cars[3].speed = 65.0f;
    for (int step = 0; step < 120; ++step) updateCars(FIXED_DT);
    check(std::abs(cars[2].aiLane - cars[3].aiLane) >= 2.5f,
          "AI gives wheel-to-wheel space when side-by-side");

    applyAiDifficulty(AiDifficulty::Professional);
    testWheelToWheel();
    return 0;
}
