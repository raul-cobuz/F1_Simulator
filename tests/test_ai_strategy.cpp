#include "Game.hpp"
#include <cstdlib>
#include <iostream>

static void check(bool result, const char* message) {
    if (!result) { std::cerr << message << '\n'; std::exit(1); }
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
    return 0;
}
