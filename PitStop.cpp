#include "Performance.hpp"
#include "Game.hpp"

void selectPitTyres(int compound) {
    auto& car = cars[focusedCar];
    if (car.pitStopActive) return;
    car.nextTireCompound = compound;
    car.explicitPitTyres = true;
    pitSelectionNotice = 2.5f;
    radioChannel.queue(RadioTopic::Tyres, std::string("Preparing ") + TIRE_COMPOUNDS[compound].name + " for your stop.", 0.0);
}

void toggleBoxRequest() {
    auto& car = cars[focusedCar];
    if (car.pitStopActive || car.pitRoute == PitRoute::Entering) return;
    car.boxRequested = !car.boxRequested;
    std::string message = car.boxRequested
        ? std::string("Box this lap. Confirmed for ") + TIRE_COMPOUNDS[car.nextTireCompound].name + "."
        : "Pit request cancelled.";
    radioChannel.queue(RadioTopic::Box, message, 0.6);
}

bool isInsidePitBox(const glm::vec3& pos, int station) {
    if (station < 0 || station >= TEAM_COUNT) return false;
    return std::abs(pos.x - pitStations[station].x) <= 6.2f && std::abs(pos.z - pitStations[station].z) <= 2.8f;
}

bool isInsidePitLane(const glm::vec3& pos) {
    return pos.x >= -116.0f && pos.x <= 116.0f && pos.z >= 47.0f && pos.z <= 59.5f;
}

int servicingCarAtStation(int station) {
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (!cars[i].retired && cars[i].pitStation == station && cars[i].pitStopActive) return i;
    }
    return -1;
}

void startPitStop(int carIndex, bool snapToBox) {
    if (carIndex < 0 || carIndex >= CAR_COUNT) return;
    CarState& state = cars[carIndex];
    if (state.pitStopActive) return;
    if (snapToBox && (pitEntryClosed() || phase == SessionPhase::Racing || phase == SessionPhase::Qualifying)) return;
    int occupant = servicingCarAtStation(state.pitStation);
    if (occupant >= 0 && occupant != carIndex) {
        if (!snapToBox) return;
        // Clear teammate from the shared team box before snapping the focused car onto the marks.
        CarState& other = cars[occupant];
        other.pitStopActive = false;
        other.pitStopTimer = 0.0f;
        other.pitStopCooldown = 6.0f;
        if (!other.manual) {
            other.pitRoute = PitRoute::Leaving;
            other.pitMergeDistance = nearestSplineDistance({126.0f, 0.0f, 40.0f});
            other.aiLane = 4.2f;
            other.laneVelocity = 0.0f;
            other.laneNudge = 0.0f;
            other.speed = 12.0f;
            other.pose = buildCarPose(pitStations[other.pitStation] + glm::vec3(8.5f, 0.0f, -2.5f), 0.0f, 0.0f, 0.0f);
            syncCarRenderState(other);
        }
    }
    state.pitStopActive = true;
    state.pitServiceDuration = PIT_STOP_DURATION + (state.frontWingDamage > 0.f ? 4.f : 0.f);
    state.boxRequested = false;
    if (carIndex == focusedCar) {
        radioChannel.queue(RadioTopic::Box, std::string("On the marks. Fitting ") +
                           TIRE_COMPOUNDS[state.nextTireCompound].name + ".", 0.0);
    }
    state.pitStopTimer = 0.0f;
    state.pitStopTireChanged = false;
    state.rules.drsActive = false;
    state.rules.drsAvailable = false;
    state.rules.drsQualified = false;
    state.rules.boosting = false;
    state.rules.penaltyHold = snapToBox ? 0.0f : state.rules.penaltyPending;
    state.velocity = glm::vec3(0.0f);
    state.speed = 0.0f;
    state.audioThrottle = state.brakeTelemetry = 0;
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    if (snapToBox) {
        state.pitStartPos = pitStations[state.pitStation];
        state.pitStartYaw = 0.0f;
        state.yaw = 0.0f;
        state.pose = buildCarPose(pitStations[state.pitStation], 0.0f, 0.0f, 0.0f);
        rebaseCarTiming(state, nearestSplineDistance(pitStations[state.pitStation]));
        syncCarRenderState(state);
        if (carIndex == focusedCar && followView == FollowView::Chase) snapChaseCamera();
    } else {
        state.pitStartPos = glm::vec3(state.pose[3].x, 0.0f, state.pose[3].z);
        state.pitStartYaw = state.yaw;
    }
    std::cout << "Pit Stop started for #" << CAR_SETUPS[carIndex].driverNumber << " "
              << CAR_SETUPS[carIndex].driverName << " (" << TEAMS[state.teamIndex].name << ")"
              << " -> changing to " << TIRE_COMPOUNDS[state.nextTireCompound].name << std::endl;
}

void resetPitState(int carIndex) {
    if (carIndex < 0 || carIndex >= CAR_COUNT) return;
    CarState& state = cars[carIndex];
    if (!state.manual && (state.pitStopActive || state.pitRoute != PitRoute::Racing)) {
        rebaseCarTiming(state, state.distance);
    }
    state.pitRoute = PitRoute::Racing;
    state.pitStopActive = false;
    state.pitStopTireChanged = false;
    state.pitStopTimer = 0.0f;
    state.rules.penaltyHold = 0.0f;
    state.pitStopCooldown = 0.0f;
    state.boxRequested = false;
    state.explicitPitTyres = false;
    fitTires(state, CAR_SETUPS[carIndex].tireCompound);
    state.nextTireCompound = state.tireCompound;
}

void updateCarPitStop(CarState& state, float dt) {
    state.pitStopCooldown = std::max(0.0f, state.pitStopCooldown - dt);
    if (!state.pitStopActive) return;

    sampleTireContacts(state);
    updateTires(state, {}, dt);
    if (state.rules.penaltyHold > 0.0f) {
        state.rules.penaltyHold = std::max(0.0f, state.rules.penaltyHold - dt);
        if (state.rules.penaltyHold == 0.0f) state.rules.penaltyPending = 0.0f;
        return;
    }

    state.pitStopTimer += dt;
    float p = glm::clamp(state.pitStopTimer / state.pitServiceDuration, 0.0f, 1.0f);
    float align = glm::smoothstep(0.0f, 0.18f, p);
    glm::vec3 pos = glm::mix(state.pitStartPos, pitStations[state.pitStation], align);
    float yaw = state.pitStartYaw + wrapAngle(0.0f - state.pitStartYaw) * align;

    float jackUp = glm::smoothstep(0.15f, 0.25f, p) * (1.0f - glm::smoothstep(0.74f, 0.84f, p));
    pos.y = 0.085f * jackUp;

    if (p >= 0.62f && !state.pitStopTireChanged) {
        fitTires(state, state.nextTireCompound);
        state.pitStopTireChanged = true;
    }

    state.velocity = glm::vec3(0.0f);
    state.speed = 0.0f;
    state.audioThrottle = state.brakeTelemetry = 0;
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.yaw = yaw;
    state.pose = buildCarPose(pos, yaw, 0.0f, 0.0f);
    updateCarTransforms(state);

    if (state.pitStopTimer >= state.pitServiceDuration) {
        state.frontWingDamage = 0;
        state.pitStopActive = false;
        state.pitStopTimer = 0.0f;
        state.pitStopCooldown = 6.0f;
        state.pitStopsCompleted++;
        state.strategy.overcutBoxLap = -1;
        if (&state == &cars[focusedCar]) {
            radioChannel.queue(RadioTopic::PitExit, std::string("Stop complete. Fresh ") +
                               TIRE_COMPOUNDS[state.tireCompound].name + ". Clear to go.", 1.0);
        }
        if (!state.manual) state.explicitPitTyres = false;
        state.pose = buildCarPose(pitStations[state.pitStation], 0.0f, 0.0f, 0.0f);
        if (!state.manual || pitAssistMode == PitAssistMode::Assisted) {
            state.pitRoute = PitRoute::Leaving;
            state.pitMergeDistance = nearestSplineDistance({126.0f, 0.0f, 40.0f});
            state.aiLane = 4.2f;
            state.laneVelocity = 0.0f;
            state.laneNudge = 0.0f;
            state.speed = 0.0f;
            state.velocity = glm::vec3(0.0f);
        }
        updateCarTransforms(state);
        std::cout << "Pit Stop complete! Fresh tires fitted: "
                  << TIRE_COMPOUNDS[state.tireCompound].name << std::endl;
    }
}

// Keep each driver's preferred slick when replacing worn tires on a dry track.
int aiPitCompound(int carIndex, float water) {
    int compound = cars[carIndex].tireCompound;
    if (water >= 0.60f) return 4;
    if (water >= 0.10f) return 3;
    return compound < 3 ? compound : std::min(CAR_SETUPS[carIndex].tireCompound, 2);
}

AiPitDecision decideAiStop(int carIndex) {
    const CarState& car = cars[carIndex];
    const int current = car.tireCompound;
    const int lap = car.timing.completedLaps;
    const int remaining = raceLaps - lap - 1; // pit entrance is just before the timing line
    const bool racing = phase == SessionPhase::Racing;
    AiPitDecision stay{PitCall::StayOut, current};
    if (racing && (remaining <= 0 || std::isfinite(winnerTime))) return stay;

    // Weight standing water more than the 30-second outlook. Keep the current
    // family inside each crossover band to avoid chasing short showers.
    float expected = racing ? glm::mix(trackWetness, forecast.front().endWetness, 0.38f) : trackWetness;
    if (weather.rain >= 0.22f && forecast.front().meanRain >= 0.18f) expected = std::max(expected, 0.16f);
    if (weather.rain >= 0.68f && forecast.front().meanRain >= 0.55f) expected = std::max(expected, 0.64f);
    int compound = current;
    if (expected > .62f || (current == 4 && expected >= .53f)) compound = 4;
    else if (expected > .13f || (current >= 3 && expected >= .075f)) compound = 3;
    else compound = aiPitCompound(carIndex, 0);
    // Standing water still matters during a rapid drying forecast.
    if (trackWetness > .72f) compound = 4;
    else if (trackWetness > .22f) compound = std::max(3, compound);
    bool crossover = compound != current;
    if (racing && compound < 3) {
        float distanceLeft = remaining * lapLength;
        compound = distanceLeft <= .68f*TIRE_COMPOUNDS[0].serviceDistance ? 0 :
                   distanceLeft <= .68f*TIRE_COMPOUNDS[1].serviceDistance ? 1 : 2;
    }
    if (needsDamageService(car)) return {PitCall::Damage, compound};
    if (crossover) return {PitCall::Weather, compound};
    // Mandatory F1 pit stop rule: every driver must complete >= 1 pit stop in races of 2+ laps or be DSQ.
    if (racing && raceLaps >= 2 && car.pitStopsCompleted == 0 && remaining >= 1) {
        int mandatoryCompound = compound;
        if (mandatoryCompound < 3 && mandatoryCompound == current) {
            mandatoryCompound = (remaining <= 4 && current != 0) ? 0 : (current == 1 ? 0 : 1);
        }
        // Absolute last chance before final lap: always pit to avoid Black Flag (DSQ).
        if (remaining == 1) return {PitCall::Mandatory, mandatoryCompound};
        // Stagger teammates across the mandatory window so teams don't double-stack.
        int preferredRem = (raceLaps <= 6)
            ? ((carIndex % 2 == 0) ? 2 : (((carIndex / 2) % 2 == 0) ? 3 : 1))
            : ((carIndex % 2 == 0) ? 2 : 1);
        if (lap >= 1 && remaining <= preferredRem) {
            bool teammatePitting = false;
            for (int j = 0; j < CAR_COUNT; ++j) {
                if (j != carIndex && !cars[j].retired && cars[j].teamIndex == car.teamIndex && isPitting(cars[j])) {
                    teammatePitting = true;
                    break;
                }
            }
            if (!teammatePitting) return {PitCall::Mandatory, mandatoryCompound};
        }
    }
    float wear = averageTireWear(car);
    bool damaged = std::any_of(car.tires.begin(), car.tires.end(), [](const TireState& tire) {
        return std::max(tire.graining, tire.blistering) > .65f;
    });
    if (wear >= .80f || damaged) return {PitCall::Wear, compound};
    if (!racing || lap < 0) return stay;
    if (car.strategy.overcutBoxLap >= 0 && lap >= car.strategy.overcutBoxLap)
        return {PitCall::EndOvercut, compound};
    if (neutralised() || isYellow(car) || compound >= 3 || remaining < 2) return stay;

    const CarState* rival = nullptr;
    double bestGap = 2.5;
    // Estimate the track position lost during pit transit and service. A car
    // directly ahead at rejoin would take the pace out of a fresh-tyre outlap.
    constexpr double pitTransitMetres = 255.0;
    double pace = std::max(20.0, car.timing.trackSpeed);
    double pitLoss = PIT_STOP_DURATION + car.rules.penaltyPending +
                     pitTransitMetres * (1.0/16.0 - 1.0/pace);
    bool clearRejoin = true;
    for (int j = 0; j < CAR_COUNT; ++j) {
        const auto& other = cars[j];
        if (j == carIndex || other.retired || std::isfinite(finishTimes[j])) continue;
        // Don't plan an elective double stack at a shared box.
        if (other.teamIndex == car.teamIndex && isPitting(other)) return stay;
        double behind = (car.timing.raceProgress() - other.timing.raceProgress()) * lapLength / pace;
        if (!isPitting(other) && behind > 0 && behind <= pitLoss && pitLoss - behind < 1.5)
            clearRejoin = false;
        double gap = raceInterval(other.timing, car.timing);
        if (gap < bestGap) { bestGap = gap; rival = &other; }
    }
    if (rival && wear >= .52f) {
        if (isPitting(*rival) && wear < .71f) return {PitCall::Extend, current};
        if (clearRejoin && !isPitting(*rival) && averageTireWear(*rival) >= .50f)
            return {PitCall::Undercut, compound};
    }
    float nextLapWear = 1.2f * lapLength / TIRE_COMPOUNDS[current].serviceDistance;
    if (wear + nextLapWear >= .86f) return {PitCall::Wear, compound};
    return stay;
}

bool commitAiPitCall(int i) {
    auto& car = cars[i];
    if (car.boxRequested) return true;
    if (phase == SessionPhase::Racing && car.strategy.decisionLap == car.timing.completedLaps) return false;
    auto decision = decideAiStop(i);
    car.strategy.decisionLap = car.timing.completedLaps;
    if (decision.call == PitCall::StayOut) return false;
    bool extending = decision.call == PitCall::Extend;
    car.strategy.overcutBoxLap = extending ? car.timing.completedLaps + 1 : -1;
    if (decision.call == PitCall::Undercut || decision.call == PitCall::Extend) {
        car.strategy.pushUntilLap = car.timing.completedLaps + 2;
    }
    if (!extending && !car.explicitPitTyres) car.nextTireCompound = decision.compound;
    if (phase == SessionPhase::Racing && (i == focusedCar ||
        std::abs(car.timing.raceProgress()-cars[focusedCar].timing.raceProgress())*lapLength < 200)) {
        const char* action = " boxing for tyre wear.";
        switch (decision.call) {
            case PitCall::Damage: action = " boxing for collision damage."; break;
            case PitCall::Weather: action = " boxing for the weather crossover."; break;
            case PitCall::Undercut: action = " boxing early for the undercut."; break;
            case PitCall::Extend: action = " staying out one more lap for the overcut."; break;
            case PitCall::EndOvercut: action = " boxing after the extended stint."; break;
            case PitCall::Mandatory: action = " boxing for the mandatory tyre change."; break;
            default: break;
        }
        std::string message = std::string(CAR_SETUPS[i].shortName) + action;
        if (!extending) message += std::string(" Fitting ") + TIRE_COMPOUNDS[car.nextTireCompound].name + ".";
        radioChannel.queue(RadioTopic::Strategy, message, 8);
    }
    return !extending;
}

void updateAiPitRoute(int carIndex, float dt) {
    CarState& car = cars[carIndex];
    const glm::vec3& stationPos = pitStations[car.pitStation];
    bool entering = car.pitRoute == PitRoute::Entering;
    glm::vec3 from = entering ? car.pitEntryPos : stationPos;
    glm::vec3 to = entering ? stationPos : lanePoint(car.pitMergeDistance, car.aiLane);
    glm::vec3 pos(car.pose[3]);
    float stationX = stationPos.x;
    float stopX = to.x;

    // Double-stack behind the team pit box if our teammate is currently occupying it,
    // and queue behind any slower car directly ahead in the pit lane.
    bool boxBusy = false;
    for (int j = 0; j < CAR_COUNT; ++j) {
        if (j == carIndex || cars[j].retired) continue;
        const CarState& other = cars[j];
        glm::vec3 otherPos(other.pose[3]);
        if (entering && other.pitStation == car.pitStation) {
            bool teammateBlockingBox = other.pitStopActive
                || (other.manual && isInsidePitBox(otherPos, car.pitStation))
                || (other.pitRoute == PitRoute::Entering && otherPos.x > pos.x);
            if (teammateBlockingBox) {
                boxBusy = true;
                stopX = std::min(stopX, stationX - 8.0f);
            }
        }
        bool otherInPits = other.pitStopActive || other.pitRoute != PitRoute::Racing || isInsidePitLane(otherPos);
        if (otherInPits && otherPos.x > pos.x && std::abs(otherPos.z - pos.z) < 2.2f) {
            stopX = std::min(stopX, otherPos.x - 7.5f);
        }
    }

    float remaining = std::max(0.0f, stopX - pos.x);
    float grip = tireGrip(car, trackWetness);
    float braking = std::max(28.0f, AI_BRAKE * grip);
    float laneCruise = PIT_SPEED_LIMIT - 1.5f; // ~74.6 km/h, safely below 80 km/h pit speed limit
    float exitMergeSpeed = (!entering && pos.x > 116.5f) ? 34.0f : laneCruise;
    float targetSpeed = (entering || stopX < to.x - 0.1f)
        ? std::min(laneCruise, std::sqrt(2.0f * (0.85f * braking) * remaining))
        : exitMergeSpeed;
    // Ensure car slows below 80 km/h before crossing pit entry line (x = -116).
    if (entering && pos.x < -116.0f) {
        float distToLine = std::max(0.0f, -116.0f - pos.x);
        float entryAllow = std::sqrt(laneCruise * laneCruise + 2.0f * braking * distToLine);
        targetSpeed = std::min(targetSpeed, entryAllow);
    }
    float oldSpeed = std::max(0.0f, car.speed);
    car.speed = oldSpeed + glm::clamp(targetSpeed - oldSpeed, -braking * dt, AI_ACCEL * grip * dt);
    if (isInsidePitLane(pos) && car.speed > PIT_SPEED_LIMIT - 0.25f) {
        car.speed = PIT_SPEED_LIMIT - 0.25f;
    }
    if (remaining <= 0.001f) car.speed = 0.0f;
    car.audioThrottle = glm::clamp((car.speed - oldSpeed)/(AI_ACCEL * dt), 0.f, 1.f);
    car.brakeTelemetry = glm::clamp((oldSpeed - car.speed)/(AI_BRAKE * dt), 0.f, 1.f);
    recoverEnergy(car, oldSpeed - car.speed);
    pos.x += std::min(remaining, car.speed * dt);
    // Use the common transit lane until the final turn into this garage.
    float startX, endX, startZ, endZ;
    if (entering && pos.x < stationX - 18.0f) {
        startX = std::min(car.pitEntryPos.x, -86.0f);
        endX = std::max(startX + 4.0f, -83.0f);
        startZ = from.z;
        endZ = 49.5f;
    } else if (entering) {
        startX = std::min(car.pitEntryPos.x, stationX - 18.0f);
        startX = std::max(startX, stationX - 24.0f);
        endX = std::max(startX + 2.0f, stationX);
        startZ = 49.5f;
        endZ = to.z;
    } else if (pos.x < 84.0f) {
        startX = stationX;
        endX = std::max(stationX + 4.0f, stationX + 18.0f);
        startZ = from.z;
        endZ = 49.5f;
    } else {
        startX = 84.0f;
        endX = std::max(88.0f, to.x);
        startZ = 49.5f;
        endZ = to.z;
    }
    float spanX = std::max(1.0f, endX - startX);
    float t = glm::clamp((pos.x - startX) / spanX, 0.f, 1.f);
    pos.z = glm::mix(startZ, endZ, t * t * (3.0f - 2.0f * t));
    float heading = -std::atan((endZ - startZ) * 6.0f * t * (1.0f - t) / spanX);
    float yawChange = wrapAngle(heading - car.yaw);
    car.steerAngle = glm::clamp(yawChange * 3.0f /
                                std::max(car.speed * dt, 0.01f), -0.45f, 0.45f);
    float travelled = glm::distance(pos, glm::vec3(car.pose[3]));
    car.gear = std::max(1, gearForSpeed(car.speed));
    car.rpm = wheelRpmForSpeed(car.speed, car.gear);
    burnFuel(car, car.audioThrottle, car.rpm, dt);
    updateTires(car, {car.speed, travelled, (car.speed - oldSpeed) / (20.0f * dt),
                      yawChange * car.speed / (DRIVE_LATERAL_LIMIT * dt)}, dt);
    spinWheels(car, travelled);
    car.yaw = heading;
    glm::vec3 fwd(std::cos(heading), 0.0f, -std::sin(heading));
    car.velocity = fwd * car.speed;
    car.roll = 0.0f;
    car.pitch = 0.0f;
    car.pose = buildCarPose(pos, heading, 0.0f, 0.0f);
    updateCarTransforms(car);

    if (pos.x < to.x - 0.001f) return;
    if (entering) {
        if (!boxBusy && servicingCarAtStation(car.pitStation) < 0) startPitStop(carIndex, false);
    } else {
        car.distance = car.pitMergeDistance;
        car.pitRoute = PitRoute::Racing;
        car.rules.pitLimiter = false;
        glm::vec3 mergeFwd(std::cos(car.yaw), 0.0f, -std::sin(car.yaw));
        car.velocity = mergeFwd * car.speed;
        car.gear = std::max(1, gearForSpeed(car.speed));
        car.rpm = wheelRpmForSpeed(car.speed, car.gear);
        if (carIndex == focusedCar && car.manual) {
            radioChannel.queue(RadioTopic::PitExit, "Pit exit clear. Full manual control restored — push!", 1.5);
        }
    }
}

int smartPitCompound(int carIndex, int lapsRemaining, int racePos) {
    const int current = cars[carIndex].tireCompound;
    const float rainNow = weather.rain;
    const float waterNow = trackWetness;
    const float nextRain = forecast.front().meanRain;
    const float nextWater = forecast.front().endWetness;

    // 1. Heavy rain / deep standing water -> Full Wet (Blue, 4)
    if (waterNow >= 0.60f ||
        (rainNow >= 0.60f && (waterNow >= 0.36f || nextWater >= 0.48f)) ||
        (waterNow >= 0.48f && nextWater >= 0.58f) ||
        (current == 4 && (waterNow >= 0.48f || rainNow >= 0.48f))) {
        return 4;
    }

    // 2. Light-to-moderate rain (20-30%+) or damp track -> Intermediate (Green, 3)
    if ((rainNow >= 0.20f && (nextRain >= 0.14f || waterNow >= 0.06f)) ||
        waterNow >= 0.14f ||
        nextWater >= 0.18f ||
        (current >= 3 && (waterNow >= 0.09f || rainNow >= 0.12f))) {
        return 3;
    }

    // 3. Dry or drying track -> optimal slick compound based on laps left & car placement
    int rem = std::max(1, lapsRemaining);
    if (rem >= 22) {
        return current == 2 ? 1 : 2;
    }
    if (rem >= 11) {
        return 2; // Hard (White) for long 1-stop stint to the finish
    }
    if (rem >= 5) {
        if (rem == 5 && racePos >= 4) return 0; // Aggressive Soft stint to attack positions ahead
        return 1; // Medium (Yellow) balanced stint to the finish
    }
    return 0; // Soft (Red) sprint for <= 4 laps remaining
}

void acceptPitSuggestion() {
    if (!pitSuggestion.active) return;
    CarState& car = cars[focusedCar];
    if (car.pitStopActive || car.pitRoute != PitRoute::Racing) {
        pitSuggestion.active = false;
        return;
    }
    car.nextTireCompound = pitSuggestion.compound;
    car.explicitPitTyres = true;
    car.boxRequested = true;
    pitSelectionNotice = 3.0f;
    pitSuggestion.active = false;
    pitSuggestion.cooldown = 20.0f;
    radioChannel.queue(RadioTopic::Box,
                       std::string("Copy that, box this lap! Crew ready with ") +
                           TIRE_COMPOUNDS[car.nextTireCompound].name + ".",
                       0.0);
}

void refusePitSuggestion() {
    if (!pitSuggestion.active) return;
    const CarState& car = cars[focusedCar];
    pitSuggestion.refusedCompound = pitSuggestion.compound;
    pitSuggestion.refusedReason = pitSuggestion.reason;
    pitSuggestion.refusedAtLap = car.timing.completedLaps;
    pitSuggestion.active = false;
    pitSuggestion.cooldown = 32.0f;
    radioChannel.queue(RadioTopic::Strategy, "Understood, staying out on current tyres. Keep pushing.", 0.0);
}

void updatePlayerPitStrategy(float dt) {
    pitSuggestion.cooldown = std::max(0.0f, pitSuggestion.cooldown - dt);

    CarState& car = cars[focusedCar];
    if (car.retired || car.pitStopActive || car.pitRoute != PitRoute::Racing ||
        phase == SessionPhase::Finished || phase == SessionPhase::Menu) {
        pitSuggestion.active = false;
        return;
    }
    if (car.boxRequested) {
        pitSuggestion.active = false;
        return;
    }
    if (pitSuggestion.active) {
        pitSuggestion.timer -= dt;
        if (pitSuggestion.timer <= 0.0f || pitEntryClosed()) {
            pitSuggestion.active = false;
            pitSuggestion.cooldown = 22.0f;
        } else if (car.tireCompound == pitSuggestion.compound &&
                   (pitSuggestion.reason == PitSuggestionReason::LightRainInters ||
                    pitSuggestion.reason == PitSuggestionReason::HeavyRainWets ||
                    pitSuggestion.reason == PitSuggestionReason::DryingSlicks)) {
            pitSuggestion.active = false;
        }
    }

    pitSuggestion.evalTimer -= dt;
    if (pitSuggestion.evalTimer > 0.0f) return;
    pitSuggestion.evalTimer = 0.85f;

    if (pitEntryClosed()) return;
    int lap = std::max(0, car.timing.completedLaps);
    int lapsRemaining = (phase == SessionPhase::Racing) ? (raceLaps - lap) : 8;
    if (phase == SessionPhase::Racing) {
        if (std::isfinite(winnerTime) || lapsRemaining <= 1) return;
        if (raceTime < 12.0 && !hasPuncture(car) && car.frontWingDamage < 0.60f) return;
    }

    const auto order = raceOrder();
    int racePos = 1;
    for (int r = 0; r < CAR_COUNT; ++r) {
        if (order[r] == focusedCar) {
            racePos = r + 1;
            break;
        }
    }
    double gapAhead = NO_TIME;
    if (racePos > 1 && !cars[order[racePos - 2]].retired) {
        gapAhead = raceInterval(cars[order[racePos - 2]].timing, car.timing);
    }

    int targetCompound = smartPitCompound(focusedCar, std::max(1, lapsRemaining - 1), racePos);
    float wear = averageTireWear(car);
    bool thermalDeg = std::any_of(car.tires.begin(), car.tires.end(), [](const TireState& t) {
        return std::max(t.graining, t.blistering) >= 0.65f;
    });

    PitSuggestionReason reason = PitSuggestionReason::None;
    bool urgent = false;

    if (hasPuncture(car) || car.frontWingDamage >= 0.50f) {
        reason = PitSuggestionReason::Damage;
        urgent = true;
    } else if (targetCompound == 4 && car.tireCompound != 4 && lapsRemaining >= 2) {
        reason = PitSuggestionReason::HeavyRainWets;
        urgent = true;
    } else if (targetCompound == 3 && car.tireCompound != 3 && lapsRemaining >= 2) {
        reason = PitSuggestionReason::LightRainInters;
        urgent = true;
    } else if (targetCompound < 3 && car.tireCompound >= 3 && lapsRemaining >= 2) {
        reason = PitSuggestionReason::DryingSlicks;
        urgent = true;
    } else if (phase == SessionPhase::Racing && raceLaps >= 2 && car.pitStopsCompleted == 0 &&
               lapsRemaining >= 2 && lapsRemaining <= (raceLaps <= 6 ? 3 : 2)) {
        reason = PitSuggestionReason::MandatoryStop;
        urgent = (lapsRemaining == 2);
        if (targetCompound < 3 && targetCompound == car.tireCompound) {
            targetCompound = (lapsRemaining <= 4 && car.tireCompound != 0) ? 0 : (car.tireCompound == 1 ? 0 : 1);
        }
    } else if (phase == SessionPhase::Racing && neutralised() && lapsRemaining >= 3 &&
               car.tireCompound < 3 && targetCompound < 3 &&
               (wear >= 0.38f || (racePos >= 3 && wear >= 0.25f && targetCompound < car.tireCompound))) {
        reason = PitSuggestionReason::SafetyCarWindow;
    } else if (phase == SessionPhase::Racing && !neutralised() && !isYellow(car) &&
               lapsRemaining >= 3 && racePos > 1 && gapAhead < 2.6 && wear >= 0.50f && targetCompound < 3) {
        reason = PitSuggestionReason::Undercut;
    } else if (lapsRemaining >= 3 && targetCompound < 3 && (wear >= 0.62f || thermalDeg)) {
        reason = PitSuggestionReason::TyreWear;
    }

    if (reason == PitSuggestionReason::None) return;

    // If a non-urgent suggestion is already active, only override it if an urgent call arises.
    if (pitSuggestion.active) {
        if (!urgent || (pitSuggestion.reason == reason && pitSuggestion.compound == targetCompound)) return;
    } else if (!urgent && pitSuggestion.cooldown > 0.0f) {
        return;
    }

    // Respect player's previous refusal unless laps have progressed or wear/conditions became critical.
    if (reason == pitSuggestion.refusedReason && targetCompound == pitSuggestion.refusedCompound) {
        int lapsSinceRefusal = car.timing.completedLaps - pitSuggestion.refusedAtLap;
        if (urgent) {
            if (lapsSinceRefusal < 1 && pitSuggestion.cooldown > 0.0f) return;
        } else {
            if (lapsSinceRefusal < 2 && wear < 0.84f) return;
        }
    }

    pitSuggestion.active = true;
    pitSuggestion.compound = targetCompound;
    pitSuggestion.reason = reason;
    pitSuggestion.timer = 22.0f;

    const char* compName = TIRE_COMPOUNDS[targetCompound].name;
    char detailBuf[192];
    std::string radioMsg;

    switch (reason) {
        case PitSuggestionReason::Damage: {
            const char* dmgType = hasPuncture(car) ? "Tyre puncture" : "Front wing damage";
            pitSuggestion.headline = "PIT CREW: URGENT DAMAGE SERVICE";
            std::snprintf(detailBuf, sizeof(detailBuf), "%s | P%d, %d laps left -> Box for %s",
                          dmgType, racePos, lapsRemaining, compName);
            radioMsg = std::string(dmgType) + " detected! Box this lap for repairs and " + compName + ".";
            break;
        }
        case PitSuggestionReason::HeavyRainWets:
            pitSuggestion.headline = "PIT CREW: HEAVY RAIN — SWITCH TO WETS";
            std::snprintf(detailBuf, sizeof(detailBuf), "Rain %.0f%%, water %.0f%% | P%d, %d laps left -> %s",
                          weather.rain * 100.0f, trackWetness * 100.0f, racePos, lapsRemaining, compName);
            radioMsg = std::string("Heavy rain now! Too wet out there — we suggest boxing this lap for ") + compName + ".";
            break;
        case PitSuggestionReason::LightRainInters:
            pitSuggestion.headline = "PIT CREW: RAIN CROSSOVER — INTERMEDIATES";
            std::snprintf(detailBuf, sizeof(detailBuf), "Rain %.0f%%, damp %.0f%% | P%d, %d laps left -> %s",
                          weather.rain * 100.0f, trackWetness * 100.0f, racePos, lapsRemaining, compName);
            radioMsg = std::string("Rain at ") + std::to_string(static_cast<int>( std::round(weather.rain * 100.0f) )) +
                       "%, track getting slippery from P" + std::to_string(racePos) +
                       ". Suggest pitting this lap for " + compName + ".";
            break;
        case PitSuggestionReason::DryingSlicks:
            pitSuggestion.headline = "PIT CREW: DRYING LINE — BACK TO SLICKS";
            std::snprintf(detailBuf, sizeof(detailBuf), "Track water %.0f%% | P%d, %d laps left -> %s",
                          trackWetness * 100.0f, racePos, lapsRemaining, compName);
            radioMsg = std::string("Track is drying fast! With ") + std::to_string(lapsRemaining) +
                       " laps left from P" + std::to_string(racePos) + ", recommend boxing for " + compName + ".";
            break;
        case PitSuggestionReason::SafetyCarWindow:
            pitSuggestion.headline = "PIT CREW: CHEAP CAUTION STOP WINDOW";
            std::snprintf(detailBuf, sizeof(detailBuf), "Caution active (Wear %.0f%%) | P%d, %d laps left -> %s",
                          wear * 100.0f, racePos, lapsRemaining, compName);
            radioMsg = std::string("Caution out — cheap pit window from P") + std::to_string(racePos) +
                       "! Suggest boxing this lap for " + compName + " to the finish.";
            break;
        case PitSuggestionReason::Undercut:
            pitSuggestion.headline = "PIT CREW: UNDERCUT STRATEGY CALL";
            std::snprintf(detailBuf, sizeof(detailBuf), "%.1fs behind P%d (Wear %.0f%%) | %d laps left -> %s",
                          gapAhead, racePos - 1, wear * 100.0f, lapsRemaining, compName);
            radioMsg = std::string("Close behind P") + std::to_string(racePos - 1) +
                       " with worn tyres. Suggest undercut this lap onto fresh " + compName + ".";
            break;
        case PitSuggestionReason::MandatoryStop:
            pitSuggestion.headline = "PIT CREW: MANDATORY PIT STOP REQUIRED";
            std::snprintf(detailBuf, sizeof(detailBuf), "0/1 mandatory stops done | P%d, %d laps left -> Box for %s or DSQ!",
                          racePos, lapsRemaining, compName);
            radioMsg = std::string("Mandatory pit stop still required! Box this lap for ") + compName +
                       " or we face a Black Flag disqualification.";
            break;
        case PitSuggestionReason::TyreWear:
        default:
            pitSuggestion.headline = "PIT CREW: PIT WINDOW OPEN";
            std::snprintf(detailBuf, sizeof(detailBuf), "Tyre wear %.0f%% | P%d, %d laps left -> %s",
                          wear * 100.0f, racePos, lapsRemaining, compName);
            radioMsg = std::string("Tyres at ") + std::to_string(static_cast<int>(std::round(wear * 100.0f))) +
                       "% wear in P" + std::to_string(racePos) + " (" + std::to_string(lapsRemaining) +
                       " laps left). Crew suggests pitting this lap for " + compName + ".";
            break;
    }
    pitSuggestion.detail = detailBuf;
    radioChannel.queue(RadioTopic::Strategy, radioMsg + " (Y: Accept / 6: Refuse)", 2.0);
}

bool canFastForwardToPit() {
    if (phase != SessionPhase::Racing && phase != SessionPhase::Practice) return false;
    if (!driveMode || pauseMenuOpen || !carsMoving) return false;
    if (phase == SessionPhase::Racing && std::isfinite(winnerTime)) return false;
    const CarState& car = cars[focusedCar];
    if (car.retired || car.pitStopActive || car.pitRoute != PitRoute::Racing) return false;
    return hasPuncture(car) || car.frontWingDamage >= 0.45f || car.floorDamage >= 0.45f;
}

void setFastForwardToPit(bool enabled) {
    CarState& car = cars[focusedCar];
    if (enabled) {
        if (fastForwardToPit || !canFastForwardToPit()) return;
        fastForwardToPit = true;
        car.boxRequested = true;
        if (!car.explicitPitTyres) {
            int lap = std::max(0, car.timing.completedLaps);
            int remLaps = (phase == SessionPhase::Racing) ? std::max(1, raceLaps - lap - 1) : 6;
            const auto order = raceOrder();
            int pos = 1;
            for (int r = 0; r < CAR_COUNT; ++r) {
                if (order[r] == focusedCar) { pos = r + 1; break; }
            }
            car.nextTireCompound = smartPitCompound(focusedCar, remLaps, pos);
        }
        // Hand steering to the safe AI limp controller while speeding up the whole race 8x.
        car.manual = false;
        car.distance = nearestSplineDistance(car.pose[3]);
        glm::vec3 tng;
        glm::vec3 center = samplePath(car.distance, tng);
        glm::vec3 fwdTrack = glm::normalize(glm::vec3(tng.x, 0.0f, tng.z));
        glm::vec3 rightTrack(-fwdTrack.z, 0.0f, fwdTrack.x);
        car.aiLane = glm::clamp(glm::dot(glm::vec3(car.pose[3]) - center, rightTrack), -4.5f, 4.5f);
        car.laneVelocity = 0.0f;
        car.laneNudge = 0.0f;
        car.overtakeTimer = 0.0f;
        car.defendTimer = 0.0f;
        car.speed = std::max(0.0f, groundSpeed(car));
        pitSuggestion.active = false;
        radioChannel.queue(RadioTopic::Strategy,
                           "Fast-forwarding limp back to the pit lane (8x). Crew standing by for repairs.",
                           0.0);
    } else {
        if (!fastForwardToPit) return;
        fastForwardToPit = false;
        if (driveMode && !car.retired) {
            car.manual = true;
            glm::vec3 fwd(std::cos(car.yaw), 0.0f, -std::sin(car.yaw));
            car.velocity = fwd * car.speed;
            car.gear = car.speed > 0.5f ? gearForSpeed(car.speed) : 1;
            car.rpm = wheelRpmForSpeed(car.speed, car.gear);
            syncHeldDriveKeys();
        }
    }
}

glm::vec3 currentPitSignalColor(int station) {
    float t = Performance::animationTime();
    bool anyServicing = false;
    bool anyRelease = false;
    bool anyApproaching = false;
    for (const CarState& car : Replay::sceneCars()) {
        if (car.pitStation != station) continue;
        if (car.pitStopActive) anyServicing = true;
        else if (car.pitStopCooldown > 3.2f) anyRelease = true;
        else if (car.pitRoute == PitRoute::Entering || isInsidePitLane(glm::vec3(car.renderPose[3]))) anyApproaching = true;
    }
    if (anyServicing)
        return glm::vec3(4.2f, 1.35f, 0.08f) * (0.55f + 0.45f * std::sin(t * 14.0f));
    if (anyRelease) {
        float flash = 0.6f + 0.4f * std::sin(t * 18.0f);
        return glm::vec3(0.15f, 4.5f, 0.55f) * flash;
    }
    if (anyApproaching) {
        float pulse = 0.7f + 0.3f * std::sin(t * 8.0f);
        return glm::vec3(0.20f, 3.6f, 1.10f) * pulse;
    }
    return glm::vec3(0.18f, 2.6f, 0.48f);
}

void computePitMechanicTransforms(int station, std::array<glm::mat4, 4>& outTransforms) {
    const auto& displayCars = Replay::sceneCars();
    const auto servicing = std::find_if(displayCars.begin(), displayCars.end(), [station](const CarState& car) {
        return !car.retired && car.pitStation == station && car.pitStopActive;
    });
    const bool active = servicing != displayCars.end();
    float t = Performance::animationTime();
    float p = active
        ? glm::clamp(servicing->pitStopTimer / servicing->pitServiceDuration, 0.0f, 1.0f)
        : 0.0f;
    float approach = active
        ? glm::smoothstep(0.0f, 0.22f, p) * (1.0f - glm::smoothstep(0.76f, 0.98f, p))
        : 0.0f;
    float work = active
        ? glm::smoothstep(0.20f, 0.28f, p) * (1.0f - glm::smoothstep(0.70f, 0.78f, p))
        : 0.0f;

    glm::vec3 boxCenter = active ? glm::vec3(servicing->renderPose[3]) : pitStations[station];
    boxCenter.y = 0.0f;

    for (int i = 0; i < 4; ++i) {
        float sideSign = (i % 2 == 0) ? -1.0f : 1.0f;
        float axleX = (i < 2) ? 1.50f : -1.50f;
        glm::vec3 standbyPos(pitStations[station].x + axleX, 0.0f, pitStations[station].z + sideSign * 2.35f);
        glm::vec3 workPos(boxCenter.x + axleX, 0.0f, boxCenter.z + sideSign * 1.48f);

        float gunJitter = work * 0.04f * std::sin(t * 34.0f + i * 1.7f);
        glm::vec3 pos = glm::mix(standbyPos, workPos, approach);
        pos.z -= sideSign * gunJitter;
        pos.y = -0.12f * work + (1.0f - approach) * 0.01f * std::sin(t * 2.5f + i);

        // Model faces +Z in local space: sideSign < 0 (Z < center) faces +Z (0 rad), sideSign > 0 faces -Z (PI rad)
        float yaw = (sideSign < 0.0f) ? 0.0f : 3.14159265f;
        float leanPitch = 0.24f * work;

        glm::mat4 m = glm::translate(glm::mat4(1.0f), pos)
                    * glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f))
                    * glm::rotate(glm::mat4(1.0f), leanPitch, glm::vec3(1.0f, 0.0f, 0.0f));
        outTransforms[i] = m;
    }
}

