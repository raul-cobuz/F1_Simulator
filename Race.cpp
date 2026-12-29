#include "Game.hpp"

size_t sectorAt(double t) {
    return std::upper_bound(SECTOR_END_T.begin(), SECTOR_END_T.end(), t) - SECTOR_END_T.begin();
}

bool isYellow(const CarState& car) {
    size_t sec = std::min(sectorAt(car.timing.splineT), yellowHold.size() - 1);
    return yellowHold[sec] > 0.0f;
}

bool drsAllowed(const CarState& car) {
    if (neutralised()) return false;
    return trackWetness < DRS_WET_LIMIT && !isYellow(car) && !isPitting(car) &&
           isOnRacingSurface(car) && car.speed > 0.0f;
}

double forwardLapGap(double from, double to) {
    double gap = to - from;
    return gap - std::floor(gap);
}

std::array<int, CAR_COUNT> raceOrder() {
    std::array<int, CAR_COUNT> order;
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [](int a, int b) {
        if (cars[a].disqualified != cars[b].disqualified) return !cars[a].disqualified;
        if (cars[a].retired != cars[b].retired) return !cars[a].retired;
        double progressA = cars[a].timing.raceProgress();
        double progressB = cars[b].timing.raceProgress();
        return progressA == progressB ? a < b : progressA > progressB;
    });
    return order;
}

double raceInterval(const CarTiming& ahead, const CarTiming& behind) {
    double laps = ahead.raceProgress() - behind.raceProgress();
    if (laps < 0.0 || laps >= 1.0) return NO_TIME;
    // At pit speed or a standstill, use the pace of the moving car.
    double speed = std::min(ahead.trackSpeed, behind.trackSpeed) < 0.5
        ? std::max(ahead.trackSpeed, behind.trackSpeed)
        : (ahead.trackSpeed + behind.trackSpeed) * 0.5;
    return speed >= 0.5 ? laps * lapLength / speed : NO_TIME;
}

const CarState* yellowCarAhead(const CarState& car) {
    const CarState* ahead = nullptr;
    double nearest = 80.0;
    for (const CarState& other : cars) {
        if (&other == &car || other.retired || isPitting(other) || !isOnRacingSurface(other) ||
            hasPuncture(other) || (neutralised() && groundSpeed(other) < 2.0f) ||
            (!neutralised() && groundSpeed(other) < 8.0f)) continue;
        double gap = forwardLapGap(car.timing.splineT, other.timing.splineT) * lapLength;
        if (gap > 0.0 && gap < nearest) {
            nearest = gap;
            ahead = &other;
        }
    }
    return ahead;
}

// Sample at driver-specific intervals in simulated time. Wet or worn tyres
// and close fights increase the chance of missing an apex.
static float mistakeRandom(AiStrategy& strategy) {
    strategy.randomState = strategy.randomState * 1664525u + 1013904223u;
    return float(strategy.randomState >> 8) / 16777216.0f;
}

static void updateAiMistake(int i, float dt, float curvature, bool fighting, bool restricted) {
    auto& car = cars[i];
    auto& strategy = car.strategy;
    if (restricted || phase != SessionPhase::Racing || std::isfinite(winnerTime)) {
        strategy.recoveryTime = 0;
        return;
    }
    strategy.recoveryTime = std::max(0.f, strategy.recoveryTime - dt);
    if (raceTime < strategy.nextMistakeCheck || car.speed < 17 || std::abs(curvature) < .009f) return;
    strategy.nextMistakeCheck = raceTime + 5 + 6*mistakeRandom(strategy);
    float risk = .018f + .065f*trackWetness + .045f*averageTireWear(car) + (fighting ? .025f : 0);
    risk *= aiProfile().mistakeMult;
    if (mistakeRandom(strategy) >= risk) return;
    strategy.recoveryTime = 1.8f;
    strategy.nextMistakeCheck = raceTime + 75 + 60*mistakeRandom(strategy);
    if (i == focusedCar || std::abs(car.timing.raceProgress()-cars[focusedCar].timing.raceProgress())*lapLength < 150)
        radioChannel.queue(RadioTopic::DriverError, std::string(CAR_SETUPS[i].shortName) +
                           " missed the apex and lost momentum.", 12);
}

double lapsRemaining(const CarState& car) {
    return std::max(0.0, raceLaps - car.timing.raceProgress());
}

float fuelLapsMargin(const CarState& car) {
    return static_cast<float>(car.fuelKg / carFuelPerLap(car) - lapsRemaining(car));
}

// Engineer-style power-unit management: protect the fuel target first, then
// spend any surplus where it buys track position (battles, pit windows, last laps).
EngineMode chooseAiEngineMode(const CarState& car, bool fighting) {
    if (phase == SessionPhase::Qualifying) return EngineMode::Push;
    if (phase != SessionPhase::Racing) return EngineMode::Normal;
    float margin = fuelLapsMargin(car);
    bool saving = car.engineMode == EngineMode::Save;
    if (margin < (saving ? 0.55f : 0.30f)) return EngineMode::Save;
    // Neutralised laps are free fuel: lift and coast behind the Safety Car / VSC.
    if (neutralised()) return EngineMode::Save;
    double remaining = lapsRemaining(car);
    float pushCostPerLap = engineModeInfo(EngineMode::Push).fuelMult - 1.0f;
    bool pushWindow = car.strategy.pushUntilLap >= car.timing.completedLaps;
    bool finalLaps = remaining <= 2.0 && margin > pushCostPerLap * static_cast<float>(remaining) + 0.30f;
    if ((fighting || pushWindow || finalLaps) && margin > 0.60f) return EngineMode::Push;
    return EngineMode::Normal;
}

void updateAiEngineMode(CarState& car, bool fighting, float dt) {
    car.strategy.modeHold = std::max(0.0f, car.strategy.modeHold - dt);
    EngineMode wanted = chooseAiEngineMode(car, fighting);
    if (wanted == car.engineMode) return;
    bool critical = wanted == EngineMode::Save && fuelLapsMargin(car) < 0.30f;
    if (car.strategy.modeHold > 0.0f && !critical && phase == SessionPhase::Racing) return;
    car.engineMode = wanted;
    car.strategy.modeHold = 4.0f;
}

namespace {
struct TrafficSample {
    float distance, lane, speed;
    bool attacking;
    bool onTrack = false;
};

// Each driver sees the same start-of-tick positions, including across the lap seam.
TrafficSample sampleTraffic(const CarState& car) {
    if (!car.manual) {
        const float limit = trackHalfWidth - 1.5f;
        return {wrapSplineDistance(car.distance), glm::clamp(car.aiLane + car.laneNudge, -limit, limit),
                car.speed, car.rules.drsActive || car.overtakeTimer > 0.f};
    }
    const float d = float(car.timing.splineT * lapLength);
    glm::vec3 forward;
    const auto centre = lanePoint(d, 0.f, &forward);
    const glm::vec3 right(-forward.z, 0.f, forward.x);
    return {d, glm::dot(glm::vec3(car.pose[3]) - centre, right),
            std::max(0.f, glm::dot(car.velocity, forward)), car.rules.drsActive};
}
}

void updateCars(float dt) {
    if (splinePoints.size() < 2) return;

    std::array<TrafficSample, CAR_COUNT> traffic{};
    for (int i = 0; i < CAR_COUNT; ++i) {
        const auto& car = cars[i];
        if (car.retired || car.pitStopActive || car.pitRoute != PitRoute::Racing ||
            isInsidePitLane(glm::vec3(car.pose[3]))) continue;
        traffic[i] = sampleTraffic(car);
        traffic[i].onTrack = true;
    }

    float wheelbase = std::max(0.1f, std::abs(coords.wheelCenters[0].x - coords.wheelCenters[2].x));

    for (int i = 0; i < CAR_COUNT; ++i) {
        CarState& state = cars[i];
        if (state.retired) continue;
        if (state.manual) continue;
        if (phase == SessionPhase::Racing && dt > 0.0f && carsMoving && !state.pitStopActive && state.pitRoute == PitRoute::Racing) {
            DamageMode effDmg = isPlayerControlledCar(state) ? damageMode : DamageMode::UltraRealistic;
            bool terminalDamage = (effDmg == DamageMode::Medium || effDmg == DamageMode::UltraRealistic) &&
                                  (state.floorDamage >= 0.92f ||
                                  (state.frontWingDamage >= 0.98f && hasPuncture(state)));
            bool outOfFuel = state.fuelKg <= 0.01f && std::abs(state.speed) < 1.0f;
            bool stuckOnTrack = !neutralised() && state.rules.slowTime > 26.0f && std::abs(state.speed) < 0.8f;
            if (terminalDamage && !(fastForwardToPit && i == focusedCar)) {
                retireCar(i, "Terminal Damage");
                continue;
            }
            if (outOfFuel) {
                retireCar(i, "Out of Fuel");
                continue;
            }
            if (stuckOnTrack) {
                retireCar(i, "Mechanical / Stuck");
                continue;
            }
        }
        if (state.pitStopActive) {
            if (carsMoving) updateCarPitStop(state, dt);
            continue;
        }
        if (phase == SessionPhase::Qualifying && !qualiActive[i]) {
            continue;
        }
        if (phase == SessionPhase::Racing && dt > 0.0f && raceTime < aiReactionDelay[i] && !(fastForwardToPit && i == focusedCar)) {
            continue;
        }
        sampleTireContacts(state);
        state.pitStopCooldown = std::max(0.0f, state.pitStopCooldown - dt);

        glm::vec3 racePosition(state.pose[3]);
        if ((phase == SessionPhase::Practice || phase == SessionPhase::Racing) && dt > 0 && carsMoving && state.pitRoute == PitRoute::Racing &&
            state.pitStopCooldown <= 0.0f &&
            racePosition.x >= -145.0f && racePosition.x <= -119.0f &&
            std::abs(racePosition.z - 40.0f) < 10.0f && !pitEntryClosed() && commitAiPitCall(i)) {
            state.pitRoute = PitRoute::Entering;
            state.pitEntryPos = racePosition;
            state.overtakeTimer = 0.0f;
            state.defendTimer = 0.0f;
        }
        if (state.pitRoute != PitRoute::Racing) {
            if (carsMoving && dt > 0.0f) updateAiPitRoute(i, dt);
            continue;
        }

        const float laneLimit = std::min(4.6f, trackHalfWidth - 1.5f);
        float grip = tireGrip(state, trackWetness);
        bool yellow = phase != SessionPhase::Qualifying && (neutralised() || isYellow(state));
        bool yielding = phase == SessionPhase::Racing && !yellow && control.blue[i];
        bool requestDrs = !yielding && (state.rules.drsAvailable || state.rules.drsActive) && drsAllowed(state);
        float qualPace = phase == SessionPhase::Qualifying ? qualiAiPaceScale[i] : 1.0f;
        float aiFuelFactor = fuelPaceFactor(state.fuelKg);
        const EngineModeInfo& modeFx = engineModeInfo(state.engineMode);
        const AiDifficultyProfile& prof = aiProfile();
        float baseSpeed = state.cruiseSpeed * aiPace * qualPace * aiFuelFactor * std::sqrt(grip) * modeFx.topSpeedMult;
        float topStraightSpeed = requestDrs ? baseSpeed / std::sqrt(DRS_DRAG_FACTOR) : baseSpeed;

        // First-lap / standing-restart caution: bigger gaps, earlier braking, fewer risky moves.
        bool racingPhase = phase == SessionPhase::Racing;
        float sinceStart = static_cast<float>(raceTime - control.restartTime);
        bool firstLap = racingPhase && state.timing.completedLaps <= 0;
        float caution = racingPhase
            ? prof.firstLapCaution * std::max(firstLap ? 1.0f : 0.0f, 1.0f - glm::smoothstep(25.0f, 45.0f, sinceStart))
            : 0.0f;
        bool lap1Restraint = caution > 0.0f && sinceStart < 10.0f + 20.0f * caution;

        // Dense multi-point lookahead curvature & conservative F1 braking envelope up to 205m.
        float nearCurvature = pathCurvature(state.distance, 6.0f);
        float farCurvature = pathCurvature(state.distance + 20.0f, 12.0f);
        float latGrip = state.cornerGrip * grip * aiPace * qualPace * aiFuelFactor;
        float brakeDecel = AI_BRAKE * grip * aiPace * glm::mix(1.0f, fuelMassFactor(state.fuelKg), 0.75f);
        float planBrakeDecel = brakeDecel * 0.88f * (1.0f - 0.06f * caution);

        float cornerSpeedLimit = topStraightSpeed * 1.12f;
        const std::array<float, 15> lookaheadOffsets{{
            0.0f, 6.0f, 12.0f, 19.0f, 27.0f, 36.0f, 47.0f, 60.0f,
            75.0f, 92.0f, 110.0f, 130.0f, 152.0f, 176.0f, 204.0f
        }};
        float contestedLimit = 1e9f;
        float tightness = 0.f;
        for (float lookDist : lookaheadOffsets) {
            const float k1 = pathCurvature(state.distance + lookDist, 5.5f);
            const float k2 = pathCurvature(state.distance + lookDist + 3.f, 5.5f);
            const float bend = std::abs(k1) > std::abs(k2) ? k1 : k2;
            const float k = std::abs(bend);
            float effK = std::max(0.0f, k - 0.0052f);
            float vCorner = effK > 1e-4f ? std::sqrt(latGrip / effK) : topStraightSpeed * 1.20f;
            float vAllowedNow = std::sqrt(vCorner * vCorner + 2.0f * planBrakeDecel * lookDist);
            cornerSpeedLimit = std::min(cornerSpeedLimit, vAllowedNow);

            // Without the full track width, brake earlier and allow for the
            // smaller turn radius on the inside. Evaluate both chicane apexes.
            const float sharp = glm::smoothstep(.018f, .07f, k);
            tightness = std::max(tightness, sharp * (1.f - glm::smoothstep(25.f, 65.f, lookDist)));
            const float inside = glm::clamp(-state.aiLane * bend, 0.f, .26f);
            const float radiusFactor = 1.f - sharp * (.06f + inside);
            const float buffer = sharp * (2.f + .055f * state.speed + 3.f * trackWetness);
            if (vCorner < topStraightSpeed) {
                contestedLimit = std::min(contestedLimit, std::sqrt(vCorner * vCorner * radiusFactor +
                    2.f * planBrakeDecel * std::max(0.f, lookDist - buffer)));
            }
        }

        // Smooth apex racing line; during standing start launch, keep orderly staggered grid lanes.
        float racingLineLane = -2.1f * std::tanh(75.0f * glm::mix(nearCurvature, farCurvature, 0.45f));
        bool launchPhase = phase == SessionPhase::Racing && (raceTime - control.restartTime) < 4.5 &&
                           std::abs(nearCurvature) < 0.007f;
        float launchBlend = launchPhase
            ? glm::smoothstep(2.6f, 4.5f, static_cast<float>(raceTime - control.restartTime))
            : 1.0f;
        float targetLane = glm::mix(glm::clamp(state.laneOffset, -laneLimit, laneLimit), racingLineLane, launchBlend);

        float selfDist = wrapSplineDistance(state.distance);
        const float poseLimit = trackHalfWidth - 1.5f;
        float selfLane = glm::clamp(state.aiLane + state.laneNudge, -poseLimit, poseLimit);

        // Which side is the inside of the next real corner (the racing line apexes at -sign(k)).
        float nextCornerK = 0.0f;
        float nextCornerDist = 1e9f;
        for (float d : {15.0f, 35.0f, 55.0f, 80.0f, 105.0f, 130.0f, 160.0f, 190.0f, 220.0f, 250.0f}) {
            float k = pathCurvature(state.distance + d, 6.0f);
            if (std::abs(k) > 0.009f) {
                nextCornerK = k;
                nextCornerDist = d;
                break;
            }
        }
        float insideSign = nextCornerK > 0.0f ? -1.0f : 1.0f;
        bool narrowTrack = trackHalfWidth < 6.0f;
        float spaceMargin = narrowTrack
            ? std::min(prof.spaceMargin + 0.20f * caution, 0.25f)
            : (prof.spaceMargin + 0.40f * caution);
        // Lanes we may use without squeezing a car that is alongside ("always leave a car's width").
        float leftBound = -laneLimit, rightBound = laneLimit;
        float concedeSpeed = -1.0f;
        int behindIndex = -1;

        struct NearbyCar {
            float gap = 0.0f;
            float lane = 0.0f;
            float speed = 0.0f;
            int idx = -1;
            bool manual = false;
        };
        std::array<NearbyCar, CAR_COUNT> nearby{};
        int nearbyCount = 0;

        float aheadGap = 1e9f, aheadLane = 0.0f, aheadSpeed = 0.0f;
        int aheadIndex = -1;
        float behindGap = -1e9f, behindLane = 0.0f, behindSpeed = 0.0f;
        bool hasSideCar = false;
        float sideDistance = 1e9f;
        float pairedLane = selfLane;
        int packAheadCount = 0;
        float slowestPackSpeed = 1e9f;
        float slowestPackGap = 1e9f;

        for (int j = 0; j < CAR_COUNT && phase != SessionPhase::Qualifying; ++j) {
            if (j == i || !traffic[j].onTrack) continue;

            const auto& other = traffic[j];
            float gap = other.distance - selfDist;
            if (gap > 0.5f * lapLength) gap -= lapLength;
            if (gap < -0.5f * lapLength) gap += lapLength;
            if (gap < -48.0f || gap > 115.0f) continue;
            const float otherLane = other.lane;
            const float otherSpeedAlong = other.speed;
            if (std::abs(otherLane) > trackHalfWidth + 1.4f) continue;

            if (nearbyCount < CAR_COUNT) {
                nearby[nearbyCount++] = {gap, otherLane, otherSpeedAlong, j, cars[j].manual};
            }

            float latDiff = otherLane - selfLane;
            // Reserve space before a closing car reaches our rear wheel and
            // until both front wings have cleared, even if a pass timer ends.
            const float width = (cars[j].manual ? 2.8f : 2.6f) + spaceMargin + .28f * tightness;
            const float predictedGap = gap + .38f * (otherSpeedAlong - state.speed);
            const bool approaching = gap * predictedGap <= 0.f || std::abs(predictedGap) < 5.5f;
            const bool overlap = std::abs(gap) < 6.4f + 1.1f * tightness ||
                                 (std::abs(gap) < 12.f && approaching);
            if (overlap && (std::abs(latDiff) > 1.35f || std::abs(gap) < 3.6f)) {
                const float side = latDiff > 0.f || (latDiff == 0.f && j > i) ? -1.f : 1.f;
                if (side < 0.f) rightBound = std::min(rightBound, otherLane - width);
                else leftBound = std::max(leftBound, otherLane + width);
                if (std::abs(latDiff) < sideDistance) {
                    hasSideCar = true;
                    sideDistance = std::abs(latDiff);
                    // Share the turn instead of both aiming at its apex.
                    // Keep the same side through a rapid change of direction.
                    float halfGap = .5f * (width + .32f);
                    float centre = glm::clamp(.5f * (selfLane + otherLane), -laneLimit + halfGap, laneLimit - halfGap);
                    // A human may choose a wider line. Never chase them across the road.
                    pairedLane = cars[j].manual ? selfLane : centre + side * halfGap;
                }
            }
            // Less than half a car of overlap while overtaking on the outside of an approaching corner: tuck in behind.
            if (racingPhase && state.overtakeTimer > 0.0f && gap > 2.6f && gap < 6.5f &&
                std::abs(latDiff) >= 1.35f && nextCornerDist < 70.0f && latDiff * insideSign > 0.0f) {
                concedeSpeed = concedeSpeed < 0.0f ? otherSpeedAlong : std::min(concedeSpeed, otherSpeedAlong);
            }
            if (gap > 0.0f && gap < aheadGap && std::abs(latDiff) < 2.35f) {
                aheadGap = gap;
                aheadLane = otherLane;
                aheadSpeed = otherSpeedAlong;
                aheadIndex = j;
            }
            if (gap < 0.0f && gap > behindGap && (std::abs(latDiff) < 3.f || state.defendTarget == j)) {
                behindGap = gap;
                behindLane = otherLane;
                behindSpeed = otherSpeedAlong;
                behindIndex = j;
            }
            if (gap > 4.0f && gap < 62.0f) {
                ++packAheadCount;
                if (otherSpeedAlong < slowestPackSpeed) {
                    slowestPackSpeed = otherSpeedAlong;
                    slowestPackGap = gap;
                }
            }
        }

        auto isCorridorClear = [&](float lane, float minGap, float maxGap, float latMargin) {
            if (std::abs(lane) > laneLimit + 0.05f) return false;
            for (int n = 0; n < nearbyCount; ++n) {
                if (nearby[n].gap > minGap && nearby[n].gap < maxGap) {
                    float m = nearby[n].manual ? latMargin + 0.25f : latMargin;
                    if (std::abs(nearby[n].lane - lane) < m) return false;
                }
            }
            return true;
        };

        // Count how many distinct lateral lanes are already occupied in the immediate passing zone (prevent 3-wide).
        int abreastAhead = 0;
        if (aheadIndex >= 0) {
            abreastAhead = 1;
            for (int n = 0; n < nearbyCount; ++n) {
                if (nearby[n].idx != aheadIndex &&
                    std::abs(nearby[n].gap - aheadGap) < 6.5f &&
                    std::abs(nearby[n].lane - aheadLane) >= 2.0f) {
                    ++abreastAhead;
                }
            }
        }

        float aheadLat = aheadIndex >= 0 ? (aheadLane - selfLane) : 0.0f;
        float behindLat = behindGap > -1e8f ? (behindLane - selfLane) : 0.0f;

        // Realistic slipstream (tow) on straights behind a car ahead.
        float slipstreamBoost = 0.0f;
        if (!yellow && !yielding && aheadIndex >= 0 && aheadGap > 4.5f && aheadGap < 38.0f && std::abs(aheadLat) < 2.2f) {
            float draftDist = 1.0f - glm::clamp((aheadGap - 5.0f) / 33.0f, 0.0f, 1.0f);
            float draftAlign = 1.0f - glm::clamp(std::abs(aheadLat) / 2.2f, 0.0f, 1.0f);
            float straightMask = 1.0f - glm::smoothstep(0.006f, 0.016f, std::abs(nearCurvature));
            slipstreamBoost = draftDist * draftAlign * straightMask * 4.2f * aiPace;
        }

        float desiredSpeed = std::min(topStraightSpeed + slipstreamBoost, cornerSpeedLimit);
        bool inBrakingOrCorner = std::abs(nearCurvature) > 0.0085f || std::abs(farCurvature) > 0.0095f ||
                                 cornerSpeedLimit < state.speed - 3.5f;

        // Distance remaining before the two-wide braking point. A lane change
        // needs time to develop before both drivers commit to the corner.
        const float roomToBrake = (contestedLimit * contestedLimit - state.speed * state.speed)
                                / (2.f * std::max(1.f, planBrakeDecel));
        const float setupDistance = state.speed * (narrowTrack ? 1.25f : .95f);
        const bool committedToBrake = inBrakingOrCorner || roomToBrake < .15f * state.speed;
        const bool rearThreat = behindGap + .55f * std::max(0.f, behindSpeed - state.speed) > -7.f;

        state.overtakeTimer = std::max(0.0f, state.overtakeTimer - dt);
        float minAttackDelta = glm::mix(2.6f, 0.7f, prof.aggression) + 1.4f * caution;
        float minAttackGap = 5.2f + 2.0f * caution;
        float maxAttackGap = glm::mix(18.0f, 32.0f, prof.aggression);
        if (yellow || yielding) {
            state.overtakeTimer = 0.0f;
            state.overtakeTarget = -1;
            state.defendTimer = 0.0f;
            state.defendTarget = -1;
        } else if (state.overtakeTimer > 0.0f) {
            bool keepOvertake = false;
            if (state.overtakeTarget >= 0 && state.overtakeTarget < CAR_COUNT && traffic[state.overtakeTarget].onTrack) {
                const float passedGap = std::remainder(traffic[state.overtakeTarget].distance - selfDist, lapLength);
                const bool alongside = passedGap <= 3.2f && passedGap >= -4.8f;
                keepOvertake = passedGap >= -5.2f && passedGap <= 28.f && (!committedToBrake || alongside);
            }
            if (keepOvertake) {
                targetLane = state.overtakeLane;
            } else {
                state.overtakeTimer = 0.0f;
                state.overtakeTarget = -1;
            }
        } else if (!launchPhase && !hasSideCar && !inBrakingOrCorner && nextCornerDist > (narrowTrack ? 85.0f : 55.0f) &&
                   abreastAhead < 2 && aheadIndex >= 0 && aheadGap > minAttackGap && aheadGap < maxAttackGap &&
                   desiredSpeed > aheadSpeed + minAttackDelta && roomToBrake > setupDistance) {
            float preferSide = nextCornerDist < 220.0f && aheadLane * insideSign < 1.2f
                ? insideSign
                : (std::abs(farCurvature) > 0.003f
                    ? (farCurvature > 0.0f ? -1.0f : 1.0f)
                    : (aheadLane >= 0.0f ? -1.0f : 1.0f));

            float stepLat = (cars[aheadIndex].manual ? 3.15f : 2.95f) + spaceMargin * 0.5f;
            float candidate1 = glm::clamp(aheadLane + preferSide * stepLat, leftBound, rightBound);
            float candidate2 = glm::clamp(aheadLane - preferSide * stepLat, leftBound, rightBound);
            float clearLat = (narrowTrack ? 2.25f : 2.45f) + spaceMargin * 0.5f;
            bool c1Valid = std::abs(candidate1 - aheadLane) >= 2.55f && isCorridorClear(candidate1, -6.5f, aheadGap + 6.0f, clearLat);
            bool c2Valid = std::abs(candidate2 - aheadLane) >= 2.55f && isCorridorClear(candidate2, -6.5f, aheadGap + 6.0f, clearLat);

            if (c1Valid || c2Valid) {
                state.overtakeLane = c1Valid ? candidate1 : candidate2;
                state.overtakeTimer = 4.2f;
                state.overtakeTarget = aheadIndex;
                targetLane = state.overtakeLane;
            }
        } else if (launchPhase && aheadIndex >= 0 && aheadGap < 20.0f && aheadSpeed < state.speed - 3.0f) {
            // Avoid a bogged/stalled car on the starting grid cleanly without swerving across occupied lanes.
            float altLane = aheadLane >= 0.0f ? -2.8f : 2.8f;
            if (isCorridorClear(altLane, -6.0f, aheadGap + 5.0f, 2.45f)) {
                targetLane = altLane;
            }
        }

        // FIA single-move defensive positioning on straights (never reactive blocking when attacker is close/alongside).
        state.defendTimer = std::max(0.0f, state.defendTimer - dt);
        state.defendCooldown = std::max(0.0f, state.defendCooldown - dt);
        if (state.defendTimer <= 0.0f) state.defendTarget = -1;
        bool holdDefence = false;
        if (!yellow && !yielding && !launchPhase && state.overtakeTimer <= 0.0f && !hasSideCar) {
            if (state.defendTimer > 0.0f) {
                bool stillBehind = behindIndex >= 0 && (state.defendTarget < 0 || behindIndex == state.defendTarget) &&
                                   behindGap > -36.0f;
                if (!stillBehind) {
                    state.defendTimer = 0.0f;
                    state.defendTarget = -1;
                } else {
                    if (rearThreat || committedToBrake) {
                        holdDefence = true;
                        // Hold current line once attacker is right on the rear wing or in braking (no late moving).
                        state.defendLane = selfLane;
                    }
                    targetLane = state.defendLane;
                }
            } else if (!committedToBrake && !rearThreat && !lap1Restraint && prof.defending >= 0.20f &&
                       behindIndex >= 0 && state.defendCooldown <= 0.0f && aheadGap > 18.0f) {
                float triggerDist = glm::mix(14.0f, 32.0f, prof.defending);
                float speedThresh = glm::mix(2.6f, 0.7f, prof.defending);
                bool attackerPushing = traffic[behindIndex].attacking;
                if (behindGap > -triggerDist && behindGap < -7.5f && std::abs(behindLat) < 3.4f &&
                    (behindSpeed > state.speed + speedThresh || (attackerPushing && prof.defending >= 0.45f))) {
                    float insideDefend = insideSign * std::min(2.75f, laneLimit - 0.4f);
                    float insideCandidate = nextCornerDist < 220.0f
                        ? insideDefend
                        : (std::abs(farCurvature) > 0.003f
                            ? glm::clamp(farCurvature > 0.0f ? -2.8f : 2.8f, -laneLimit, laneLimit)
                            : glm::clamp(selfLane + glm::clamp(behindLat, -1.8f, 1.8f) * 0.65f, -3.0f, 3.0f));
                    insideCandidate = glm::clamp(insideCandidate, leftBound, rightBound);
                    if (isCorridorClear(insideCandidate, -6.5f, 16.0f, 2.50f + spaceMargin * 0.5f)) {
                        state.defendTimer = glm::mix(1.8f, 3.2f, prof.defending);
                        state.defendCooldown = glm::mix(16.0f, 7.5f, prof.defending);
                        state.defendLane = insideCandidate;
                        state.defendTarget = behindIndex;
                        targetLane = state.defendLane;
                        if (racingPhase && behindIndex == selectedDriver && i != selectedDriver) {
                            radioChannel.queue(RadioTopic::Battle,
                                               std::string(CAR_SETUPS[i].shortName) + " is covering the inside line.", 18.0);
                        }
                    }
                }
            }
        }

        const bool defending = state.defendTimer > 0.f && !yielding && !yellow;
        if (hasSideCar || defending) desiredSpeed = std::min(desiredSpeed, contestedLimit);
        if (hasSideCar) {
            targetLane = pairedLane;
            state.defendTimer = 0.f;
            state.defendTarget = -1;
        }
        // Keep lateral ordering even when boxed in by two rivals.
        if (leftBound > -laneLimit || rightBound < laneLimit) {
            if (leftBound <= rightBound) {
                targetLane = glm::clamp(targetLane, leftBound, rightBound);
            } else {
                targetLane = glm::clamp(0.5f * (leftBound + rightBound), -laneLimit, laneLimit);
            }
        }
        if (concedeSpeed >= 0.0f) {
            desiredSpeed = std::min(desiredSpeed, std::max(0.0f, concedeSpeed * 0.96f));
        }

        bool straight = std::max(std::abs(nearCurvature), std::abs(farCurvature)) < 0.008f;
        bool closingToPass = aheadIndex >= 0 && aheadGap < 34.0f && prof.aggression >= 0.55f &&
                             desiredSpeed > aheadSpeed + 0.6f;
        bool fighting = state.overtakeTimer > 0.0f || state.defendTimer > 0.0f || closingToPass;
        if (carsMoving && dt > 0.0f) {
            updateAiEngineMode(state, fighting, dt);
        }
        float batteryReserve = state.rules.boosting ? 0.05f : 0.15f;
        bool deployErs = !yellow && straight && fighting && state.rules.battery > batteryReserve &&
                         state.engineMode != EngineMode::Save;

        // Safe kinematic car-following against ANY car blocking our current OR target lane up to 110m ahead.
        float blockGap = 1e9f;
        float blockSpeed = 0.0f;
        for (int n = 0; n < nearbyCount; ++n) {
            if (nearby[n].gap <= 0.0f) continue;
            float margin = nearby[n].manual ? 2.40f : 2.20f;
            bool inCurrentCorridor = std::abs(nearby[n].lane - selfLane) < margin;
            bool inTargetCorridor = std::abs(nearby[n].lane - targetLane) < margin;
            if ((inCurrentCorridor || inTargetCorridor) && nearby[n].gap < blockGap) {
                blockGap = nearby[n].gap;
                blockSpeed = nearby[n].speed;
            }
        }

        if (blockGap < 110.0f) {
            float minHeadway = 7.2f + 2.4f * caution + (0.14f + 0.04f * caution) * state.speed;
            float safeDist = std::max(0.0f, blockGap - minHeadway);
            float followBrake = (0.85f - 0.10f * caution) * brakeDecel;
            float followLimit = std::sqrt(std::max(0.0f, blockSpeed * blockSpeed + 2.0f * followBrake * safeDist));
            if (blockGap < minHeadway) {
                followLimit = std::min(followLimit, std::max(0.0f, blockSpeed - 0.6f * (minHeadway - blockGap)));
            }
            desiredSpeed = std::min(desiredSpeed, followLimit);
        }

        // Dense pack / Lap-1 Turn-1 concertina anticipation: prevent accordion pileups into heavy braking zones.
        if (packAheadCount >= 3 && slowestPackGap < 58.0f && slowestPackSpeed < state.speed - 6.0f) {
            float packBuffer = std::max(0.0f, slowestPackGap - (11.0f + 3.0f * caution + 0.12f * state.speed));
            float packSpeedLimit = std::sqrt(std::max(0.0f, slowestPackSpeed * slowestPackSpeed + 2.0f * (0.80f * brakeDecel) * packBuffer));
            desiredSpeed = std::min(desiredSpeed, packSpeedLimit);
        }

        const CarState* yellowAhead = yellow ? yellowCarAhead(state) : nullptr;
        double yellowGap = yellowAhead
            ? forwardLapGap(state.timing.splineT, yellowAhead->timing.splineT) * lapLength : NO_TIME;
        if (yellow) {
            desiredSpeed = std::min(desiredSpeed, baseSpeed * 0.80f);
            if (yellowAhead) {
                float clearance = std::max(0.0, yellowGap - 8.5);
                float followSpeed = static_cast<float>(yellowAhead->timing.trackSpeed) + std::sqrt(2.0f * brakeDecel * clearance);
                desiredSpeed = std::min(desiredSpeed, followSpeed);
            }
        }

        if (neutralised()) desiredSpeed = std::min(desiredSpeed, control.limits[i]);
        else if (yielding && straight) {
            desiredSpeed *= 0.88f;
            bool left = selfLane < 0.0f;
            float yieldLane = left ? -3.8f : 3.8f;
            bool trafficOnYieldSide = behindGap > -35.0f && (left ? behindLat < -1.0f : behindLat > 1.0f);
            if (!trafficOnYieldSide && !hasSideCar && isCorridorClear(yieldLane, -6.0f, 20.0f, 2.35f))
                targetLane = yieldLane;
        }
        if (carsMoving && dt > 0.0f) {
            updateAiMistake(i, dt, nearCurvature, fighting, yellow || yielding);
            if (state.strategy.recoveryTime > 0) {
                float severity = std::sin(3.14159f * state.strategy.recoveryTime / 1.8f);
                desiredSpeed *= 1.f - 0.08f * severity;
                if (!hasSideCar && blockGap > 18.0f) {
                    float driftLane = glm::clamp(targetLane + std::copysign(0.65f * severity, nearCurvature),
                                                 -laneLimit, laneLimit);
                    if (isCorridorClear(driftLane, -5.0f, 14.0f, 2.40f)) targetLane = driftLane;
                }
                deployErs = requestDrs = false;
            }
            if (hasPuncture(state)) {
                desiredSpeed = std::min(desiredSpeed, 20.0f);
                float limpLane = selfLane >= 0.0f ? 4.1f : -4.1f;
                if (!hasSideCar && isCorridorClear(limpLane, -6.0f, 18.0f, 2.35f)) targetLane = limpLane;
                deployErs = requestDrs = false;
            }
            float oldSpeed = state.speed;
            bool hasFuel = state.fuelKg > 0.01f || phase == SessionPhase::Practice;
            state.rules.drsActive = requestDrs && hasFuel && desiredSpeed + 0.05f >= oldSpeed;
            float boost = deploymentFraction(state, hasFuel && deployErs && desiredSpeed > oldSpeed + 0.3f, dt);
            if (!hasFuel) {
                float drag = aerodynamicDrag(oldSpeed, false) * (1.0f + 0.35f * state.floorDamage);
                state.speed = std::max(0.0f, state.speed - (drag + 2.2f) * dt);
            } else if (desiredSpeed > state.speed) {
                float speedRatio = glm::clamp(state.speed / std::max(topStraightSpeed, 1.0f), 0.0f, 1.0f);
                float accel = (AI_ACCEL * grip * aiPace * modeFx.powerMult + (slipstreamBoost > 0.5f ? 1.8f : 0.0f))
                            * glm::mix(1.06f, 0.58f, speedRatio);
                accel += aerodynamicDrag(oldSpeed, false) - aerodynamicDrag(oldSpeed, state.rules.drsActive)
                       - .35f*state.floorDamage*aerodynamicDrag(oldSpeed, state.rules.drsActive)
                       + boost * ERS_ACCEL * grip;
                state.speed = std::min(desiredSpeed, state.speed + accel * dt);
            } else {
                state.speed = std::max(desiredSpeed, state.speed - brakeDecel * dt);
            }
            if (yellowAhead) {
                // Preserve order even if the incident starts too close for the braking envelope.
                double allowedTravel = std::max(0.0, yellowGap - 2.0);
                state.speed = std::min(state.speed, static_cast<float>(allowedTravel / dt));
            }
            state.brakeTelemetry = glm::clamp((oldSpeed - state.speed) / (AI_BRAKE * dt), 0.f, 1.f);
            recoverEnergy(state, oldSpeed - state.speed);
            state.speed = std::max(0.0f, state.speed - surfaceRollingResistance(state, state.speed) * dt);
            // Smooth, planted F1 lane transitions (no erratic battle-royale swerving).
            float lateralRate = hasSideCar ? 3.4f : (state.overtakeTimer > 0.0f ? 2.9f : 2.2f);
            float laneError = targetLane - state.aiLane;
            float targetRate = glm::clamp(1.65f * laneError, -lateralRate, lateralRate) * std::sqrt(grip);
            state.laneVelocity += (targetRate - state.laneVelocity) * (1.0f - std::exp(-4.8f * dt));
            if (holdDefence) state.laneVelocity = 0.f;
            // Damp residual steering before it carries us through the protected space.
            if (hasSideCar && leftBound <= rightBound) {
                const float towardLeft = std::min(0.f, (leftBound - selfLane) * 4.8f);
                const float towardRight = std::max(0.f, (rightBound - selfLane) * 4.8f);
                state.laneVelocity = glm::clamp(state.laneVelocity, towardLeft, towardRight);
            }
            state.aiLane = glm::clamp(state.aiLane + state.laneVelocity * dt, -laneLimit, laneLimit);
            state.laneNudge *= std::exp(-2.8f * dt);
            float travelled = state.speed * dt;
            float lateralAcceleration = nearCurvature * state.speed * state.speed;
            float scrub = glm::smoothstep(latGrip * 0.78f, latGrip * 1.25f, std::abs(lateralAcceleration));
            state.audioSlip = scrub;
            bool onThrottle = hasFuel && desiredSpeed >= oldSpeed - 0.05f && state.speed >= oldSpeed - 0.05f;
            state.audioThrottle = !onThrottle ? 0.0f
                : glm::clamp(0.75f + (state.speed - oldSpeed) / (dt * 12.0f) +
                             0.25f * glm::clamp(state.speed / std::max(topStraightSpeed, 1.0f), 0.0f, 1.0f),
                             0.0f, 1.0f);
            state.gear = gearForSpeed(state.speed);
            state.rpm = wheelRpmForSpeed(state.speed, state.gear);
            burnFuel(state, state.audioThrottle, state.rpm, dt);
            updateTires(state, {state.speed, travelled, (state.speed - oldSpeed) / (20.0f * dt),
                                lateralAcceleration / DRIVE_LATERAL_LIMIT, scrub, scrub}, dt);
            state.distance = std::fmod(state.distance + travelled, lapLength);
            spinWheels(state, travelled);
        }

        float effectiveLane = glm::clamp(state.aiLane + state.laneNudge, -poseLimit, poseLimit);
        glm::vec3 forwardNow;
        glm::vec3 position = lanePoint(state.distance, effectiveLane, &forwardNow);
        float heading = std::atan2(-forwardNow.z, forwardNow.x);

        const float lookahead = 3.5f * state.scale;
        glm::vec3 aheadForward;
        glm::vec3 ahead = lanePoint(state.distance + lookahead, effectiveLane, &aheadForward);
        float yawDelta = wrapAngle(std::atan2(-aheadForward.z, aheadForward.x) - heading);
        float pathCurvature = yawDelta / lookahead;

        float steerTarget = glm::clamp(std::atan(wheelbase * state.scale * pathCurvature), -0.45f, 0.45f);
        float rollTarget = glm::clamp(pathCurvature * state.speed * state.speed * 0.00022f, -0.055f, 0.055f);

        float responseDt = carsMoving ? dt : 0.0f;
        state.steerAngle += (steerTarget - state.steerAngle) * (1.0f - std::exp(-11.0f * responseDt));
        state.roll += (rollTarget - state.roll) * (1.0f - std::exp(-7.0f * responseDt));
        state.pitch = std::atan2(ahead.y - position.y, lookahead);

        heading -= std::atan2(state.laneVelocity, std::max(1.0f, state.speed));
        state.yaw = heading;
        state.pose = buildCarPose(position, heading, state.roll, state.pitch);
        updateCarTransforms(state);
    }
    if (dt > 0 && carsMoving && (phase == SessionPhase::Racing || phase == SessionPhase::Practice))
        resolveAiImpacts();
}

void recordTimingSegment(CarTiming& timing, double fromT, double toT, double fromTime, double toTime) {
    if (!std::isfinite(timing.lapStartedAt) || toT <= fromT) return;

    auto crossingTime = [=](double gate) {
        return fromTime + (toTime - fromTime) * (gate - fromT) / (toT - fromT);
    };

    while (timing.nextSample <= LAP_TRACE_STEPS) {
        double gate = static_cast<double>(timing.nextSample) / LAP_TRACE_STEPS;
        if (gate > toT) break;
        timing.lapTrace[timing.nextSample++] = crossingTime(gate) - timing.lapStartedAt;
    }

    while (timing.nextSector < SECTOR_END_T.size() && SECTOR_END_T[timing.nextSector] <= toT) {
        size_t sectorIndex = timing.nextSector++;
        double time = crossingTime(SECTOR_END_T[sectorIndex]);
        SectorTiming& sector = timing.sectors[sectorIndex];
        sector.last = time - timing.sectorStartedAt;
        sector.crossedAt = time;
        sector.deltaToPreviousBest = std::isfinite(sector.best) ? sector.last - sector.best : NO_TIME;
        sector.wasSessionBest = sector.last <= sessionBestSectors[sectorIndex];
        sector.wasPersonalBest = sector.last < sector.best;
        sector.best = std::min(sector.best, sector.last);
        sessionBestSectors[sectorIndex] = std::min(sessionBestSectors[sectorIndex], sector.last);
        if (&timing == &cars[focusedCar].timing && sectorIndex < 2 && sector.wasPersonalBest) {
            char message[96];
            std::snprintf(message, sizeof(message), "Sector %zu in %.3f. %s best.", sectorIndex + 1, sector.last,
                          sector.last == sessionBestSectors[sectorIndex] ? "Session" : "Personal");
            radioChannel.queue(RadioTopic::Sector, message, 7.0);
        }
        timing.sectorStartedAt = time;
    }
}

void updateRaceTiming(double dt) {
    if (!carsMoving || lapLength <= 0.0f) return;
    double tickStart = raceTime;
    raceTime += dt;
    for (CarState& car : cars) {
        int carIdx = static_cast<int>(&car - cars.data());
        if (car.retired) continue;
        if (phase == SessionPhase::Racing && std::isfinite(finishTimes[carIdx])) continue;
        if (phase == SessionPhase::Qualifying && !qualiActive[carIdx]) continue;
        CarTiming& timing = car.timing;
        bool wasContinuous = timing.continuousStep;
        timing.continuousStep = true;
        glm::vec3 position(car.pose[3]);
        bool projectPosition = car.manual || car.pitStopActive || car.pitRoute != PitRoute::Racing;
        float prevHint = static_cast<float>(timing.splineT * lapLength);
        float distance = projectPosition
            ? (wasContinuous ? nearestSplineDistanceNear(position, prevHint, nullptr, 70, 80.0f)
                             : nearestSplineDistance(position))
            : car.distance;
        double prevT = timing.splineT;
        double currT = static_cast<double>(wrapSplineDistance(distance)) / lapLength;
        double change = currT - prevT;
        double step = change - std::round(change);
        double splineTravel = step * lapLength;
        if (projectPosition) {
            double travelled = glm::distance(position, car.prev.position);
            // Only rebase on an actual cross-circuit teleport (never on tight chicane inner-apex
            // curvature jumps, kerb cuts, spins, or brief reverses).
            if (std::abs(splineTravel) > 220.0 && travelled > 40.0) {
                rebaseCarTiming(car, distance);
                continue;
            }
        }

        timing.splineT = currT;
        timing.trackSpeed = std::max(0.0, splineTravel / dt);
        if (step < 0.0 && change > 0.5) {
            --timing.completedLaps;
            timing.lapStartedAt = NO_TIME;
        }
        if (step <= 0.0) continue;

        if (change < -0.5) {
            double finishTime = tickStart + dt * (1.0 - prevT) / step;
            crossTimes[&car - cars.data()] = finishTime;
            recordTimingSegment(timing, prevT, 1.0, tickStart, finishTime);
            if (std::isfinite(timing.lapStartedAt)) {
                timing.lastLap = finishTime - timing.lapStartedAt;
                if (&car == &cars[focusedCar]) {
                    char message[120];
                    if (timing.lastLap < timing.bestLap) {
                        std::snprintf(message, sizeof(message), "%.3f seconds. %s best lap.", timing.lastLap,
                                      timing.lastLap < sessionBestLap ? "Session" : "Personal");
                    } else {
                        std::snprintf(message, sizeof(message), "Lap %.3f. %.2f seconds off your best.",
                                      timing.lastLap, timing.lastLap - timing.bestLap);
                    }
                    const SectorTiming& s3 = timing.sectors.back();
                    std::string report(message);
                    if (s3.wasPersonalBest) report += s3.last == sessionBestSectors.back()
                        ? " Fastest final sector in the session." : " Personal best final sector.";
                    radioChannel.queue(RadioTopic::Lap, report, 6.0);
                }
                if (timing.lastLap < timing.bestLap) {
                    timing.bestLap = timing.lastLap;
                    timing.bestTrace = timing.lapTrace;
                    sessionBestLap = std::min(sessionBestLap, timing.bestLap);
                }
                if (&car == &cars[focusedCar] && timing.lastLap > 10.0 &&
                    !car.pitStopActive && car.pitRoute == PitRoute::Racing && !car.retired && !car.disqualified) {
                    std::array<double, 3> secs{{
                        timing.sectors[0].last, timing.sectors[1].last, timing.sectors[2].last
                    }};
                    const std::string& circName = circuitCatalog()[selectedCircuit].name;
                    if (personalRecords.recordLap(circName, car.tireCompound, timing.lastLap, secs,
                                                  trackWetness > 0.08f, CAR_SETUPS[focusedCar].driverCode)) {
                        radioChannel.queue(RadioTopic::Lap, "New all-time personal best for this compound!", 6.0);
                    }
                }
                if (!neutralised() && car.lapFuelNormalKg > 0.15f) {
                    car.fuelPerLapEstimate = car.fuelPerLapEstimate <= 0.0f
                        ? car.lapFuelNormalKg
                        : glm::mix(car.fuelPerLapEstimate, car.lapFuelNormalKg, 0.5f);
                }
            }
            car.lapFuelNormalKg = 0.0f;
            ++timing.completedLaps;
            startTimedLap(timing, finishTime);
            recordTimingSegment(timing, 0.0, currT, finishTime, raceTime);
        } else {
            recordTimingSegment(timing, prevT, currT, tickStart, raceTime);
        }
    }
}

double liveLapDelta(const CarTiming& timing) {
    if (!std::isfinite(timing.lapStartedAt) || !std::isfinite(timing.bestLap)) return NO_TIME;
    double sample = timing.splineT * LAP_TRACE_STEPS;
    int index = std::min(LAP_TRACE_STEPS - 1, static_cast<int>(sample));
    double fraction = sample - index;
    double reference = timing.bestTrace[index] +
                       (timing.bestTrace[index + 1] - timing.bestTrace[index]) * fraction;
    return (raceTime - timing.lapStartedAt) - reference;
}

void requestRadioReport() {
    const auto& timing = cars[focusedCar].timing;
    const auto order = raceOrder();
    double delta = liveLapDelta(timing);
    char pace[64] = "No reference lap yet.";
    if (std::isfinite(delta)) std::snprintf(pace, sizeof(pace), "Delta %+.2f seconds.", delta);
    char gap[72] = "Leading the race.";
    if (order.front() != focusedCar) {
        const auto& leader = cars[order.front()].timing;
        double laps = leader.raceProgress() - timing.raceProgress();
        double seconds = raceInterval(leader, timing);
        if (laps >= 1.0) std::snprintf(gap, sizeof(gap), "%d lap(s) behind the leader.", static_cast<int>(laps));
        else if (std::isfinite(seconds)) std::snprintf(gap, sizeof(gap), "%.2f seconds to the leader.", seconds);
        else std::snprintf(gap, sizeof(gap), "Gap unavailable.");
    }
    radioChannel.queue(RadioTopic::Report, std::string(pace) + " " + gap + " " + forecastSummary(), 3.0);
}

void addRacePenalty(CarState& car, RacePenalty reason) {
    car.rules.penaltyTotal += RACE_PENALTY_SECONDS;
    car.rules.penaltyPending += RACE_PENALTY_SECONDS;
    car.rules.lastPenalty = reason;
}

bool crossedForward(const CarState& car, double gate) {
    double previousT = car.prev.progress - std::floor(car.prev.progress);
    double distance = forwardLapGap(previousT, gate);
    return car.timing.continuousStep && distance > 0.0 &&
           car.timing.raceProgress() - car.prev.progress >= distance;
}

void updateRaceRules(float dt) {
    if (!carsMoving || lapLength <= 0.0f) return;
    bool playerWasYellow = isYellow(cars[focusedCar]);
    for (float& hold : yellowHold) hold = std::max(0.0f, hold - dt);

    for (CarState& car : cars) {
        if (car.retired) {
            car.rules.slowTime = 0.0f;
            car.rules.pitSpeeding = false;
            continue;
        }
        float speed = groundSpeed(car);
        bool onPitLane = isInsidePitLane(glm::vec3(car.pose[3]));
        if (&car == &cars[focusedCar] && onPitLane && !isInsidePitLane(car.prev.position)) {
            radioChannel.queue(RadioTopic::PitEntry,
                               pitAssistMode == PitAssistMode::Assisted
                                   ? "Pit assist engaged. Auto-controlling pit lane speed and box stop."
                                   : "Pit lane. Watch the 80 km/h limit.",
                               12.0);
        }
        if (pitEntryClosed() && car.manual && onPitLane && !isInsidePitLane(car.prev.position))
            addRacePenalty(car, RacePenalty::ClosedPit);
        if (!onPitLane) car.rules.pitSpeeding = false;
        bool assistedPitActive = car.manual && pitAssistMode == PitAssistMode::Assisted && car.pitRoute != PitRoute::Racing;
        if (car.manual && !assistedPitActive && onPitLane && !car.pitStopActive && speed > PIT_SPEED_LIMIT + 0.25f &&
            !car.rules.pitSpeeding) {
            addRacePenalty(car, RacePenalty::PitSpeeding);
            car.rules.pitSpeeding = true;
        }

        if (isPitting(car)) {
            car.rules.slowTime = 0.0f;
            continue;
        }
        if (phase == SessionPhase::Qualifying) {
            car.rules.slowTime = 0.0f;
            continue;
        }
        bool standingLaunchGrace = phase == SessionPhase::Racing && raceTime - control.restartTime < 6.0;
        bool stopped = !standingLaunchGrace && speed < 2.5f;
        // Only treat deep excursions beyond kerbs at low/moderate speed as a yellow-flag hazard (not normal kerb riding!).
        glm::vec3 tangent;
        glm::vec3 center = samplePath(car.timing.splineT * lapLength, tangent);
        glm::vec3 pos(car.pose[3]);
        float latDist = glm::distance(glm::vec2(pos.x, pos.z), glm::vec2(center.x, center.z));
        bool deepOffTrackHazard = !standingLaunchGrace && latDist > (trackHalfWidth + KERB_WIDTH + 0.8f) && speed < 26.0f;
        bool suddenSlowdown = !standingLaunchGrace && car.timing.continuousStep && car.prev.speed - speed > 1.4f && speed < 8.0f;
        car.rules.slowTime = stopped ? car.rules.slowTime + dt : 0.0f;
        bool limping = hasPuncture(car) && speed < 14.0f;
        bool slowHazard = car.rules.slowTime >= 1.1f || suddenSlowdown || limping;
        if (deepOffTrackHazard || (slowHazard && (car.manual || !isYellow(car) || !yellowCarAhead(car)))) {
            size_t sec = std::min(sectorAt(car.timing.splineT), yellowHold.size() - 1);
            yellowHold[sec] = 2.5f;
        }
    }

    if (phase == SessionPhase::Racing && !neutralised() && !playerWasYellow && isYellow(cars[focusedCar])) {
        size_t sec = std::min(sectorAt(cars[focusedCar].timing.splineT), yellowHold.size() - 1);
        radioChannel.queue(RadioTopic::DriverError,
                           "Yellow flag in Sector " + std::to_string(sec + 1) +
                               ". Caution — auto-slowing, no overtaking in this sector.",
                           8.0);
    }

    // Compare the same two cars before and after the tick, including passes of lapped cars.
    if (phase != SessionPhase::Qualifying) {
        for (CarState& car : cars) {
            if (car.retired) continue;
            double advance = car.timing.raceProgress() - car.prev.progress;
            if (!car.manual || !car.timing.continuousStep || advance <= 0.0 ||
                isPitting(car) || isInsidePitLane(car.prev.position)) continue;
            for (const CarState& other : cars) {
                if (&other == &car || other.retired || !other.timing.continuousStep || isPitting(other) ||
                    isInsidePitLane(other.prev.position) || !isOnRacingSurface(other) || hasPuncture(other)) continue;
                double before = other.prev.progress - car.prev.progress;
                before -= std::round(before);
                double after = before + (other.timing.raceProgress() - other.prev.progress) - advance;
                if (before <= 0.0 || after > 0.0) continue;
                double progressAtPass = car.prev.progress + advance * before / (before - after);
                double passT = progressAtPass - std::floor(progressAtPass);
                size_t passSec = std::min(sectorAt(passT), yellowHold.size() - 1);
                float minValidSpeed = neutralised() ? 2.0f : 8.0f;
                if ((neutralised() || yellowHold[passSec] > 0.0f) && groundSpeed(other) > minValidSpeed) {
                    addRacePenalty(car, RacePenalty::YellowPass);
                }
            }
        }
    }

    const auto order = raceOrder();
    for (int row = 0; row < CAR_COUNT; ++row) {
        CarState& car = cars[order[row]];
        if (car.retired) continue;
        RaceRules& rules = car.rules;
        double t = car.timing.splineT;
        double interval = NO_TIME;
        if (row > 0 && !cars[order[row - 1]].retired && !isPitting(cars[order[row - 1]])) {
            interval = raceInterval(cars[order[row - 1]].timing, car.timing);
        }

        bool permitted = drsAllowed(car) && car.timing.raceProgress() >= car.prev.progress;
        bool inZone = forwardLapGap(mainStraightDrs.start, t) <
                      forwardLapGap(mainStraightDrs.start, mainStraightDrs.end);
        if (phase == SessionPhase::Qualifying) {
            rules.drsQualified = permitted;
            rules.drsAvailable = permitted && inZone;
        } else {
            if (!permitted || crossedForward(car, mainStraightDrs.end)) rules.drsQualified = false;
            if (permitted && crossedForward(car, mainStraightDrs.detection)) rules.drsQualified = interval < 1.0;
            rules.drsAvailable = permitted && inZone && rules.drsQualified && interval < 1.0;
        }
        if (!permitted || !inZone) rules.drsActive = false;
        rules.drsAngle += ((rules.drsActive ? -0.34f : 0.0f) - rules.drsAngle) * (1.0f - std::exp(-14.0f * dt));
    }
}

void updateTrackWetness(float dt) {
    if (!carsMoving) return;
    weather.advance(dt);
    weatherRadio.refreshIn -= dt;
    WeatherPhase phase = weather.phase();
    if (weatherRadio.refreshIn > 0.0 && phase == weatherRadio.previousPhase) return;
    forecast = weather.forecast();
    weatherRadio.refreshIn = 1.0;
    int advice = suggestedTyres();
    int tyreBand = std::max(0, advice - 2); // Slick, intermediate or wet
    if (phase != weatherRadio.previousPhase) {
        const char* alerts[] = {"Clear weather ahead.", "Light rain starting.", "Rain intensifying.", "Track drying."};
        radioChannel.queue(RadioTopic::Weather, std::string(alerts[static_cast<int>(phase)]) + " " +
            forecastSummary() + " Recommend " + TIRE_COMPOUNDS[advice].name + ".", 2.0);
    } else if (weatherRadio.previousTyreBand >= 0 && tyreBand != weatherRadio.previousTyreBand) {
        radioChannel.queue(RadioTopic::Crossover, std::string("Crossover update. Recommend ") +
                           TIRE_COMPOUNDS[advice].name + ". " + forecastSummary(), 8.0);
    }
    weatherRadio.previousPhase = phase;
    weatherRadio.previousTyreBand = tyreBand;
}

