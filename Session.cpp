#include "Game.hpp"

void enterDriveMode() {
    driveMode = true;
    if (!onboard()) followView = FollowView::Chase;
    cameraTour = false;

    CarState& state = cars[focusedCar];
    state.pitRoute = PitRoute::Racing;
    state.manual = true;
    state.rules.drsActive = false;
    state.rules.boosting = false;
    state.yaw = std::atan2(-state.pose[0][2], state.pose[0][0]);
    glm::vec3 forward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
    state.velocity = forward * state.speed;
    state.gear = state.speed > 0.5f ? gearForSpeed(state.speed) : (phase == SessionPhase::Grid ? 0 : 1);
    state.rpm = wheelRpmForSpeed(state.speed, state.gear);
    state.shiftTimer = 0.0f;
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.reverseHoldTime = 0.0f;
    state.reverseArmed = false;
    syncCarRenderState(state);
    snapChaseCamera();
}

void exitDriveMode() {
    fastForwardToPit = false;
    CarState& state = cars[focusedCar];
    state.manual = false;
    state.pitStopActive = false;
    state.pitStopTimer = 0.0f;
    state.rules.penaltyHold = 0.0f;
    state.rules.drsActive = false;
    state.rules.boosting = false;
    state.speed = std::max(0.0f, state.speed);
    state.laneVelocity = 0.0f;
    state.laneNudge = 0.0f;
    state.velocity = glm::vec3(0.0f);
    state.distance = nearestSplineDistance(state.pose[3]);
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.reverseHoldTime = 0.0f;
    state.reverseArmed = false;
    syncCarRenderState(state);
    driveMode = false;
    if (onboard()) {
        snapChaseCamera();
        myCamera.setView(chasePosition, chaseTarget);
    }
    followView = FollowView::Free;
    taaFirstFrame = true;
}

void resetFocusedCar() {
    CarState& state = cars[focusedCar];
    bool wasPitting = state.pitStopActive || state.pitRoute != PitRoute::Racing;
    state.pitRoute = PitRoute::Racing;
    state.pitStopActive = false;
    state.pitStopTimer = 0.0f;
    state.rules.penaltyHold = 0.0f;
    float hint = static_cast<float>(state.timing.splineT * lapLength);
    float distance = state.timing.continuousStep
        ? nearestSplineDistanceNear(state.pose[3], hint, nullptr, 70, 80.0f)
        : nearestSplineDistance(state.pose[3]);
    float lane = state.manual ? 0.0f : state.laneOffset;

    glm::vec3 forward;
    glm::vec3 position = lanePoint(distance, lane, &forward);
    state.distance = distance;
    state.yaw = std::atan2(-forward.z, forward.x);
    state.speed = state.manual ? 0.0f : state.cruiseSpeed;
    state.gear = state.manual ? 1 : gearForSpeed(state.speed);
    state.rpm = wheelRpmForSpeed(state.speed, state.gear);
    state.shiftTimer = 0.0f;
    state.laneNudge = 0.0f;
    state.aiLane = lane;
    state.laneVelocity = 0.0f;
    state.overtakeTimer = 0.0f;
    state.overtakeTarget = -1;
    state.defendTimer = 0.0f;
    state.defendCooldown = 0.0f;
    state.defendTarget = -1;
    state.velocity = glm::vec3(0.0f);
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.reverseHoldTime = 0.0f;
    state.reverseArmed = false;
    state.pose = buildCarPose(position, state.yaw, 0.0f, 0.0f);
    if (wasPitting) {
        rebaseCarTiming(state, distance);
    } else if (lapLength > 0.0f) {
        state.timing.splineT = static_cast<double>(wrapSplineDistance(distance)) / lapLength;
        state.timing.trackSpeed = 0.0;
        state.timing.continuousStep = false;
        state.rules.drsActive = false;
        state.rules.drsAngle = 0.0f;
        state.rules.boosting = false;
        state.rules.slowTime = 0.0f;
    }
    syncCarRenderState(state);
    if (followView == FollowView::Chase) snapChaseCamera();
}

void evaluateLaunch(float revs, double reaction) {
    launchRevs = revs;
    launchTime = raceTime;
    reactionTime = reaction;
    launchEvaluated = true;
    if (jumpStartPenalty) {
        launchQuality = 0.78f;
        launchWheelspin = 0.25f;
        launchVerdict = "JUMP START (+5s PENALTY)";
        return;
    }
    if (revs >= LAUNCH_OPT_MIN && revs <= LAUNCH_OPT_MAX) {
        if (std::abs(revs - LAUNCH_OPT_SWEET) <= 0.055f) {
            launchQuality = 1.18f;
            launchWheelspin = 0.03f;
            launchVerdict = "OPTIMAL LAUNCH!";
        } else {
            launchQuality = 1.10f;
            launchWheelspin = 0.08f;
            launchVerdict = "GOOD LAUNCH";
        }
    } else if (revs < LAUNCH_OPT_MIN) {
        launchQuality = glm::mix(0.56f, 0.92f, glm::clamp(revs / LAUNCH_OPT_MIN, 0.0f, 1.0f));
        launchWheelspin = 0.0f;
        launchVerdict = revs < 0.40f ? "ANTI-STALL / BOGGED" : "LOW REVS START";
    } else {
        float over = glm::clamp((revs - LAUNCH_OPT_MAX) / (1.0f - LAUNCH_OPT_MAX), 0.0f, 1.0f);
        launchQuality = glm::mix(0.90f, 0.72f, over);
        launchWheelspin = glm::mix(0.35f, 0.95f, over);
        launchVerdict = "EXCESSIVE WHEELSPIN";
    }
}

void syncHeldDriveKeys() {
    std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
    GLFWwindow* win = myWindow.getWindow();
    if (!win) return;
    for (int i = 0; i < static_cast<int>(InputBindings::ACTION_COUNT); ++i) {
        int k = gamepad.bindings.keys[static_cast<size_t>(i)];
        if (k >= 0 && k < 1024) pressedKeys[k] = glfwGetKey(win, k) == GLFW_PRESS;
    }
    pressedKeys[GLFW_KEY_RIGHT_SHIFT] = glfwGetKey(win, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
}

void enterMenu() {
    Replay::clear();
    phase = SessionPhase::Menu;
    pauseMenuOpen = false;
    fastForwardToPit = false;
    pitSuggestion = {};
    weatherRadio = {};
    driveMode = false;
    cameraTour = false;
    showUI = false;
    followView = FollowView::Free;
    litStartLights = 0;
    clutchHeld = false;
    clutchArmed = false;
    std::iota(raceGridOrder.begin(), raceGridOrder.end(), 0);
    cars = {};
    initCars();
    updateCars(0.0f);
    for (CarState& state : cars) {
        state.speed = 0.0f;
        syncCarRenderState(state);
    }
    cars[selectedDriver].setup = clampGarageSetup(playerSetup);
    focusedCar = selectedDriver;
    cursorDisabled = false;
    taaFirstFrame = true;
    std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
    if (GLFWwindow* win = myWindow.getWindow()) {
        glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

void setPauseMenuOpen(bool open) {
    pauseMenuOpen = open;
    GLFWwindow* win = myWindow.getWindow();
    if (pauseMenuOpen) {
        cursorDisabled = false;
        std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
        if (win) glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    } else {
        cursorDisabled = !showUI;
        firstMouse = true;
        ignoreMouseUntil = glfwGetTime() + 0.25;
        if (win) glfwSetInputMode(win, GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        syncHeldDriveKeys();
    }
}

void restartCurrentSession() {
    pauseMenuOpen = false;
    if (phase == SessionPhase::Qualifying) {
        startQualifying(selectedGridMode);
    } else if (phase == SessionPhase::Practice) {
        startSession(true, true);
    } else {
        startSession(false, false);
    }
}

void retireCar(int carIndex, const char* reason) {
    if (carIndex < 0 || carIndex >= CAR_COUNT) return;
    CarState& car = cars[carIndex];
    if (car.retired) return;
    car.retired = true;
    car.retireReason = (reason && reason[0] != '\0') ? reason : "Retired";
    car.speed = 0.0f;
    car.velocity = glm::vec3(0.0f);
    car.timing.trackSpeed = 0.0;
    car.pitStopActive = false;
    car.pitRoute = PitRoute::Racing;
    car.rules.drsActive = false;
    car.rules.boosting = false;
    finishTimes[carIndex] = NO_TIME;

    if (carIndex == selectedDriver) {
        fastForwardToPit = false;
        pauseMenuOpen = false;
        driveMode = false;
        cursorDisabled = false;
        std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
        if (GLFWwindow* win = myWindow.getWindow()) {
            glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        }
        radioChannel.queue(RadioTopic::Report, std::string("Car retired: ") + car.retireReason + ".", 0.0);
        if (phase == SessionPhase::Qualifying) {
            qualiCurrentTime[selectedDriver] = NO_TIME;
            finishQualifyingRound();
        } else if (phase == SessionPhase::Racing || phase == SessionPhase::Grid) {
            phase = SessionPhase::Finished;
        }
    } else if (phase == SessionPhase::Racing) {
        radioChannel.queue(RadioTopic::Damage,
                           std::string(CAR_SETUPS[carIndex].shortName) + " has retired (" + car.retireReason + ").", 4.0);
    }
}

void startQualifyingRound(int round) {
    Replay::clear();
    pauseMenuOpen = false;
    fastForwardToPit = false;
    pitSuggestion = {};
    resetBroadcastHistory();
    qualiRound = round;
    qualiComplete = false;
    cars = {};
    raceTime = 0.0;
    sessionBestLap = NO_TIME;
    sessionBestSectors.fill(NO_TIME);
    yellowHold.fill(0.0f);
    weather = WeatherDirector{};
    weather.dynamic = dynamicWeatherStart;
    weather.manualPhase = WeatherPhase::Clear;
    weatherRadio = {};
    forecast = weather.forecast();
    radioChannel.changeDriver();
    carsMoving = true;
    driveMode = cameraTour = false;
    followView = FollowView::Free;
    focusedCar = selectedDriver;
    initCars();

    static std::mt19937 qGen(std::random_device{}());
    std::uniform_real_distribution<float> formDist(0.988f, 1.012f);
    float roundPace = round == 1 ? 0.985f : round == 2 ? 1.005f : round == 3 ? 1.025f : 1.000f;

    for (int i = 0; i < CAR_COUNT; ++i) {
        CarState& car = cars[i];
        qualiCurrentTime[i] = NO_TIME;
        qualiAiPaceScale[i] = roundPace * formDist(qGen);
        if (!qualiActive[i]) {
            car.speed = 0.0f;
            car.timing.trackSpeed = 0.0;
            continue;
        }
        // Rolling flying-lap approach onto the Monza main straight (140m before Start/Finish).
        float lane = (i == selectedDriver) ? 0.0f : ((i % 5) - 2) * 0.9f;
        car.distance = -140.0f;
        car.laneOffset = lane;
        car.aiLane = lane;
        car.speed = 68.0f;
        car.gear = gearForSpeed(car.speed);
        car.rpm = wheelRpmForSpeed(car.speed, car.gear);
        car.shiftTimer = 0.0f;
        car.fuelKg = QUALI_FUEL_KG;
        car.initialFuelKg = QUALI_FUEL_KG;
        car.engineMode = EngineMode::Push;
        car.lapFuelNormalKg = 0.0f;
        car.fuelPerLapEstimate = 0.0f;
        car.lowFuelWarned = false;
        car.criticalFuelWarned = false;
        car.fuelAdviceAt = -1e9;
        car.rules.battery = 1.0f;
        if (i == selectedDriver) car.setup = clampGarageSetup(playerSetup);
        fitTires(car, 0, true); // Fresh preheated Soft tyres for Qualifying
        car.nextTireCompound = 0;
        rebaseCarTiming(car, car.distance);
        car.timing.completedLaps = -1;
        car.timing.trackSpeed = car.speed;
    }

    updateCars(0.0f);
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (!qualiActive[i]) continue;
        glm::vec3 fwd;
        glm::vec3 pos = lanePoint(cars[i].distance, cars[i].laneOffset, &fwd);
        cars[i].yaw = std::atan2(-fwd.z, fwd.x);
        cars[i].pose = buildCarPose(pos, cars[i].yaw, 0.0f, 0.0f);
        syncCarRenderState(cars[i]);
    }

    crossTimes.fill(NO_TIME);
    finishTimes.fill(NO_TIME);
    clutchHeld = false;
    clutchArmed = false;
    jumpStartPenalty = false;
    launchEvaluated = true;
    litStartLights = 0;
    phase = SessionPhase::Qualifying;
    enterDriveMode();
    followView = selectedStartCamera == 1 ? FollowView::Cockpit
               : selectedStartCamera == 2 ? FollowView::TCam
               : FollowView::Chase;
    snapChaseCamera();

    const char* msg = round == 0 ? "One-shot qualifying. Push on the flying lap, DRS is free on the straight."
                    : round == 1 ? "Q1 underway. Top fifteen advance to Q2. Push!"
                    : round == 2 ? "Q2 underway. Top ten make the Q3 shootout. Give it everything!"
                                 : "Q3 pole shootout! One flying lap for pole position.";
    radioChannel.queue(RadioTopic::Report, msg, 0.0);

    showUI = false;
    cursorDisabled = true;
    firstMouse = taaFirstFrame = true;
    syncHeldDriveKeys();
    if (GLFWwindow* win = myWindow.getWindow()) {
        glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    }
}

void startQualifying(GridMode mode) {
    selectedGridMode = mode;
    qualiComplete = false;
    qualiPlayerEliminated = false;
    qualiPlayerElimRound = 0;
    qualiActive.fill(true);
    qualiEliminatedIn.fill(0);
    qualiRoundRanking.clear();
    for (auto& rt : qualiRoundTimes) rt.fill(NO_TIME);
    std::iota(raceGridOrder.begin(), raceGridOrder.end(), 0);
    startQualifyingRound(mode == GridMode::OneShotQuali ? 0 : 1);
}

void simulateRemainingQualiRound(int round, std::vector<int>& survivors) {
    static std::mt19937 simGen(std::random_device{}());
    std::uniform_real_distribution<double> deltaDist(round == 2 ? -0.60 : -0.75, round == 2 ? -0.10 : -0.15);
    int prevSlot = round - 2; // 0 for Q2 (from Q1), 1 for Q3 (from Q2)
    int curSlot = round - 1;
    for (int carIdx : survivors) {
        double base = std::isfinite(qualiRoundTimes[carIdx][prevSlot])
            ? qualiRoundTimes[carIdx][prevSlot]
            : (116.0 - 0.12 * (CAR_COUNT - 1 - carIdx));
        qualiRoundTimes[carIdx][curSlot] = std::max(70.0, base + deltaDist(simGen));
    }
    std::sort(survivors.begin(), survivors.end(), [&](int a, int b) {
        return qualiRoundTimes[a][curSlot] < qualiRoundTimes[b][curSlot];
    });
    if (round == 2) {
        for (int pos = 10; pos < static_cast<int>(survivors.size()); ++pos) {
            raceGridOrder[pos] = survivors[pos];
            qualiEliminatedIn[survivors[pos]] = 2;
        }
        survivors.resize(std::min<size_t>(10, survivors.size()));
    } else if (round == 3) {
        for (int pos = 0; pos < static_cast<int>(survivors.size()); ++pos) {
            raceGridOrder[pos] = survivors[pos];
        }
    }
}

void finishQualifyingRound() {
    int slot = qualiRound == 0 ? 0 : (qualiRound - 1);
    qualiRoundRanking.clear();
    double fallbackRef = std::isfinite(qualiCurrentTime[selectedDriver]) ? qualiCurrentTime[selectedDriver] : 95.0;
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (!qualiActive[i]) continue;
        if (cars[i].retired) {
            qualiCurrentTime[i] = NO_TIME;
            qualiRoundTimes[i][slot] = NO_TIME;
            qualiRoundRanking.push_back(i);
            continue;
        }
        if (!std::isfinite(qualiCurrentTime[i])) {
            if (cars[i].timing.completedLaps >= 0 && std::isfinite(cars[i].timing.lapStartedAt)) {
                double progress = std::max(0.15, cars[i].timing.splineT);
                qualiCurrentTime[i] = (raceTime - cars[i].timing.lapStartedAt) / progress;
            } else {
                qualiCurrentTime[i] = fallbackRef + 8.0 + 0.1 * i;
            }
        }
        qualiRoundTimes[i][slot] = qualiCurrentTime[i];
        qualiRoundRanking.push_back(i);
    }
    std::sort(qualiRoundRanking.begin(), qualiRoundRanking.end(), [](int a, int b) {
        bool finA = std::isfinite(qualiCurrentTime[a]);
        bool finB = std::isfinite(qualiCurrentTime[b]);
        if (finA != finB) return finA;
        if (!finA) return a < b;
        return qualiCurrentTime[a] < qualiCurrentTime[b];
    });

    if (qualiRound == 0) {
        for (int p = 0; p < CAR_COUNT; ++p) raceGridOrder[p] = qualiRoundRanking[p];
        qualiComplete = true;
    } else if (qualiRound == 1) {
        for (int p = 15; p < CAR_COUNT; ++p) {
            raceGridOrder[p] = qualiRoundRanking[p];
            qualiEliminatedIn[qualiRoundRanking[p]] = 1;
        }
        qualiActive.fill(false);
        std::vector<int> survivors(qualiRoundRanking.begin(), qualiRoundRanking.begin() + 15);
        for (int c : survivors) qualiActive[c] = true;
        if (!qualiActive[selectedDriver]) {
            qualiPlayerEliminated = true;
            qualiPlayerElimRound = 1;
            simulateRemainingQualiRound(2, survivors);
            simulateRemainingQualiRound(3, survivors);
            qualiComplete = true;
        }
    } else if (qualiRound == 2) {
        for (int p = 10; p < 15; ++p) {
            raceGridOrder[p] = qualiRoundRanking[p];
            qualiEliminatedIn[qualiRoundRanking[p]] = 2;
        }
        qualiActive.fill(false);
        std::vector<int> survivors(qualiRoundRanking.begin(), qualiRoundRanking.begin() + 10);
        for (int c : survivors) qualiActive[c] = true;
        if (!qualiActive[selectedDriver]) {
            qualiPlayerEliminated = true;
            qualiPlayerElimRound = 2;
            simulateRemainingQualiRound(3, survivors);
            qualiComplete = true;
        }
    } else if (qualiRound == 3) {
        for (int p = 0; p < 10; ++p) raceGridOrder[p] = qualiRoundRanking[p];
        qualiComplete = true;
    }

    phase = SessionPhase::QualiResults;
    driveMode = false;
    cursorDisabled = false;
    std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
    if (GLFWwindow* win = myWindow.getWindow()) {
        glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
}

static void prepareStartLights() {
    clutchHeld = false;
    clutchArmed = false;
    jumpStartPenalty = false;
    launchEvaluated = false;
    launchQuality = 1.0f;
    launchWheelspin = 0.0f;
    launchVerdict.clear();
    launchTime = 0;
    reactionTime = NO_TIME;
    litStartLights = 0;
    startClock = gridRevs = launchRevs = 0;
    static std::mt19937 generator(std::random_device{}());
    lightsOutAt = 5.0f + std::uniform_real_distribution<float>(0.6f, 2.4f)(generator);
    std::uniform_real_distribution<float> aiReactDist(0.18f, 0.42f);
    for (int i = 0; i < CAR_COUNT; ++i) {
        aiReactionDelay[i] = aiReactDist(generator);
    }
}

void restartSuspendedRace() {
    resetBroadcastHistory();
    fastForwardToPit = false;
    pitSuggestion = {};
    auto order = raceOrder();
    for (int row = 0; row < CAR_COUNT; ++row) {
        int carIdx = order[row];
        auto& car = cars[carIdx];
        if (car.retired) {
            car.speed = 0.0f;
            car.velocity = {};
            car.rules.slowTime = 0.0f;
            continue;
        }
        car.distance = CAR_SETUPS[row].gridOffset;
        car.aiLane = car.laneOffset = CAR_SETUPS[row].laneOffset;
        car.pitRoute = PitRoute::Racing;
        car.pitStopActive = false;
        car.pitStopTimer = 0.0f;
        car.pitStopTireChanged = false;
        car.pitStopCooldown = 0.0f;
        car.rules.penaltyHold = 0.0f;
        car.rules.slowTime = 0.0f;
        car.rules.pitSpeeding = false;
        car.rules.pitLimiter = false;
        car.rules.battery = 1.0f;

        // Garage service under Red Flag: repair all damage and fit fresh preheated tyres.
        car.frontWingDamage = 0.0f;
        car.floorDamage = 0.0f;
        car.pitServiceDuration = PIT_STOP_DURATION;
        int remLaps = std::max(1, raceLaps - std::max(0, car.timing.completedLaps));
        int restartCompound = (carIdx == selectedDriver && car.explicitPitTyres)
            ? car.nextTireCompound
            : smartPitCompound(carIdx, remLaps, row + 1);
        fitTires(car, restartCompound, true);
        car.nextTireCompound = car.tireCompound;
        car.explicitPitTyres = false;
        car.boxRequested = false;

        car.strategy.decisionLap = -100;
        car.strategy.overcutBoxLap = -1;
        car.strategy.pushUntilLap = -100;
        car.strategy.modeHold = 0.0f;
        car.strategy.recoveryTime = 0;
        car.overtakeTarget = -1;
        car.defendCooldown = 0.0f;
        car.defendTarget = -1;
        car.engineMode = EngineMode::Normal;
        car.lapFuelNormalKg = 0.0f;
        car.laneNudge = car.laneVelocity = car.overtakeTimer = car.defendTimer = 0.0f;
        car.steerAngle = car.roll = car.pitch = 0.0f;
        car.reverseHoldTime = 0.0f;
        car.reverseArmed = false;

        glm::vec3 tangent;
        auto p = lanePoint(car.distance, car.aiLane, &tangent);
        car.yaw = std::atan2(-tangent.z, tangent.x);
        car.pose = buildCarPose(p, car.yaw, 0, 0);
        car.speed = 0.0f;
        car.gear = 0;
        car.rpm = ENGINE_IDLE_RPM;
        car.shiftTimer = 0.0f;
        car.velocity = {};
        rebaseCarTiming(car, car.distance);
        car.timing.completedLaps = std::max(-1, car.timing.completedLaps - 1);
        syncCarRenderState(car);
    }
    auto strikes = control.infringements;
    control = {};
    control.infringements = strikes;
    control.restartTime = raceTime;
    yellowHold.fill(0);
    prepareStartLights();
    for (auto& delay : aiReactionDelay) delay += raceTime;
    phase = SessionPhase::Grid;
    if (!cars[selectedDriver].retired) {
        radioChannel.queue(RadioTopic::Report,
                           std::string("Garage repairs complete. Fresh ") +
                               TIRE_COMPOUNDS[cars[selectedDriver].tireCompound].name +
                               " fitted for the standing restart.",
                           0.0);
    }
    snapChaseCamera();
}

void startSession(bool practice, bool resetGridOrder) {
    Replay::clear();
    pauseMenuOpen = false;
    fastForwardToPit = false;
    pitSuggestion = {};
    resetBroadcastHistory();
    if (resetGridOrder) {
        std::iota(raceGridOrder.begin(), raceGridOrder.end(), 0);
    }
    control = {};
    cars = {};
    raceTime = 0;
    sessionBestLap = NO_TIME;
    sessionBestSectors.fill(NO_TIME);
    yellowHold.fill(0);
    weather = WeatherDirector{};
    weather.dynamic = dynamicWeatherStart;
    weather.manualPhase = WeatherPhase::Clear;
    weatherRadio = {};
    forecast = weather.forecast();
    radioChannel.changeDriver();
    carsMoving = true;
    driveMode = cameraTour = false;
    followView = FollowView::Free;
    focusedCar = selectedDriver;
    initCars();
    cars[selectedDriver].setup = clampGarageSetup(playerSetup);
    if (!practice) {
        fitTires(cars[selectedDriver], selectedStartTyre, true);
        cars[selectedDriver].nextTireCompound = selectedStartTyre;
    }
    updateCars(0);
    float aiFuel = startingFuelForSession(practice ? SessionPhase::Practice : SessionPhase::Racing, raceLaps);
    float playerFuel = practice ? PRACTICE_FUEL_KG : raceFuelLoadKg(raceLaps, playerFuelLoad);
    for (int i = 0; i < CAR_COUNT; ++i) {
        auto& car = cars[i];
        car.fuelKg = (i == selectedDriver) ? playerFuel : aiFuel;
        car.initialFuelKg = car.fuelKg;
        car.engineMode = EngineMode::Normal;
        car.lapFuelNormalKg = 0.0f;
        car.fuelPerLapEstimate = 0.0f;
        car.lowFuelWarned = false;
        car.criticalFuelWarned = false;
        car.fuelAdviceAt = -1e9;
        if (!practice) {
            car.speed = car.timing.trackSpeed = 0;
            car.gear = 0;
            car.rpm = ENGINE_IDLE_RPM;
        } else {
            car.gear = gearForSpeed(car.speed);
            car.rpm = wheelRpmForSpeed(car.speed, car.gear);
        }
        car.shiftTimer = 0.0f;
        syncCarRenderState(car);
    }
    prepareStartLights();
    finalLapRadioSent = false;
    winnerTime = NO_TIME;
    finishTimes.fill(NO_TIME);
    crossTimes.fill(NO_TIME);
    phase = practice ? SessionPhase::Practice : SessionPhase::Grid;
    if (!practice) {
        enterDriveMode();
        followView = selectedStartCamera == 1 ? FollowView::Cockpit
                   : selectedStartCamera == 2 ? FollowView::TCam
                   : FollowView::Chase;
        snapChaseCamera();
        radioChannel.queue(RadioTopic::Report,
                           manualClutchMode
                               ? "All cars on the grid. Hold Left Ctrl and tune revs into the green window."
                               : "All cars on the grid. Feather W to hold optimal launch RPM for lights out.",
                           0.0);
    }
    showUI = false;
    cursorDisabled = true;
    firstMouse = taaFirstFrame = true;
    syncHeldDriveKeys();
    if (GLFWwindow* win = myWindow.getWindow()) {
        glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    }
}

void sessionTick() {
    if (pauseMenuOpen) return;
    if (phase == SessionPhase::Menu || phase == SessionPhase::Garage || phase == SessionPhase::RaceSetup ||
        phase == SessionPhase::QualiResults || phase == SessionPhase::Finished) return;
    if (phase==SessionPhase::Racing && control.flag==ControlFlag::Red) {
        if (carsMoving) control.elapsed+=FIXED_DT;
        if (control.elapsed>=8) restartSuspendedRace();
        return;
    }
    if (phase == SessionPhase::Qualifying) {
        snapshotCars();
        updateTrackWetness(FIXED_DT);
        if (driveMode) updateManualCar(cars[focusedCar], FIXED_DT);
        updateCars(FIXED_DT);
        crossTimes.fill(NO_TIME);
        updateRaceTiming(FIXED_DT);
        updateRaceRules(FIXED_DT);
        processMovement(FIXED_DT);
        sampleBroadcastHistory();
        for (int i = 0; i < CAR_COUNT; ++i) {
            if (!qualiActive[i] || std::isfinite(qualiCurrentTime[i])) continue;
            if (cars[i].timing.completedLaps >= 1 && std::isfinite(cars[i].timing.lastLap)) {
                qualiCurrentTime[i] = cars[i].timing.lastLap;
            }
        }
        if (std::isfinite(qualiCurrentTime[selectedDriver])) {
            finishQualifyingRound();
        }
        return;
    }
    const bool clutchInput = gamepad.isKeyDown(InputAction::Clutch) || (gamepad.useGamepad() && gamepad.clutch);
    const float throttleInput = std::max(gamepad.isKeyDown(InputAction::Throttle) ? 1.0f : 0.0f,
                                         gamepad.useGamepad() ? gamepad.throttle : 0.0f);
    if (phase == SessionPhase::Grid) {
        startClock += FIXED_DT;
        int lit = std::clamp(static_cast<int>(startClock), 0, 5);
        if (lit > litStartLights) {
            litStartLights = lit;
            startBeepHz = 523.0f;
            ++startBeepSeq;
        }
        if (clutchInput) clutchArmed = true;
        if (clutchArmed && !clutchInput && startClock >= 1.0f &&
            startClock < lightsOutAt && !jumpStartPenalty) {
            jumpStartPenalty = true;
            addRacePenalty(cars[focusedCar], RacePenalty::JumpStart);
            radioChannel.queue(RadioTopic::Report, "Jump start detected. Five second penalty.", 0.0);
        }
    }
    if (phase == SessionPhase::Grid || clutchHeld) {
        float target = throttleInput;
        gridRevs += (target - gridRevs) * (1.0f - std::exp(-FIXED_DT * (target > 0.5f ? 3.1f : 1.9f)));
        cars[focusedCar].gear = (clutchInput || clutchHeld) ? 1 : 0;
        cars[focusedCar].rpm = ENGINE_IDLE_RPM + (ENGINE_REDLINE_RPM - ENGINE_IDLE_RPM) * gridRevs;
        if (phase == SessionPhase::Grid && startClock >= lightsOutAt) {
            litStartLights = 0;
            startBeepHz = 1046.0f;
            ++startBeepSeq;
            clutchHeld = clutchInput;
            cars[focusedCar].gear = 1;
            phase = SessionPhase::Racing;
            if (!clutchHeld && (throttleInput > 0.15f || !manualClutchMode)) {
                evaluateLaunch(gridRevs, 0.0);
            }
        } else if (clutchHeld && !clutchInput) {
            clutchHeld = false;
            cars[focusedCar].gear = 1;
            evaluateLaunch(gridRevs, raceTime-control.restartTime);
        }
        if (phase == SessionPhase::Grid) return;
    }
    if (phase == SessionPhase::Racing && !clutchHeld && !launchEvaluated && throttleInput > 0.15f) {
        evaluateLaunch(gridRevs, raceTime-control.restartTime);
    }
    snapshotCars();
    updateTrackWetness(FIXED_DT);
    if (driveMode && !clutchHeld && !fastForwardToPit) updateManualCar(cars[focusedCar], FIXED_DT);
    updateCars(FIXED_DT);
    if (fastForwardToPit) {
        const CarState& focus = cars[focusedCar];
        bool arrivedAtBox = focus.pitStopActive;
        bool noLongerDamaged = focus.pitRoute == PitRoute::Racing &&
                               !hasPuncture(focus) && focus.frontWingDamage < 0.45f && focus.floorDamage < 0.45f;
        if (arrivedAtBox || focus.retired || !driveMode || noLongerDamaged ||
            control.flag == ControlFlag::Red || std::isfinite(winnerTime)) {
            setFastForwardToPit(false);
        }
    }
    crossTimes.fill(NO_TIME);
    updateRaceTiming(FIXED_DT);
    updateRaceRules(FIXED_DT);
    if (driveMode && (phase == SessionPhase::Racing || phase == SessionPhase::Practice)) {
        updatePlayerPitStrategy(FIXED_DT);
    }
    processMovement(FIXED_DT);
    sampleBroadcastHistory();
    if (phase != SessionPhase::Racing) return;
    updateRaceControl(FIXED_DT);
    if (!finalLapRadioSent && raceLaps > 1 && cars[selectedDriver].timing.completedLaps == raceLaps - 1) {
        finalLapRadioSent = true;
        radioChannel.queue(RadioTopic::Report, "Final lap! Push to the chequered flag.", 0.0);
    }
    for (int i = 0; i < CAR_COUNT; ++i)
        if (cars[i].timing.completedLaps >= raceLaps) winnerTime = std::min(winnerTime, crossTimes[i]);
    if (!std::isfinite(winnerTime)) return;
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (std::isfinite(crossTimes[i]) && crossTimes[i] >= winnerTime && !std::isfinite(finishTimes[i])) {
            finishTimes[i] = crossTimes[i];
            if (raceLaps >= 2 && !cars[i].retired && cars[i].pitStopsCompleted < 1) {
                cars[i].disqualified = true;
                if (i == selectedDriver) {
                    radioChannel.queue(RadioTopic::Report,
                                       "Black flag! Disqualified for failing to complete the mandatory pit stop.", 0.0);
                }
            }
        }
    }
    if (std::isfinite(finishTimes[selectedDriver])) {
        phase = SessionPhase::Finished;
        cursorDisabled = false;
        if (GLFWwindow* win = myWindow.getWindow()) {
            glfwSetInputMode(win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        }
    }
}

std::array<int, CAR_COUNT> finalClassification() {
    std::array<int, CAR_COUNT> order;
    std::iota(order.begin(), order.end(), 0);
    auto effectiveTime = [](int idx) {
        return std::isfinite(finishTimes[idx]) ? finishTimes[idx] + cars[idx].rules.penaltyPending : NO_TIME;
    };
    auto rankGroup = [](int idx) {
        if (cars[idx].disqualified) return 2; // DSQ always at the bottom
        if (cars[idx].retired) return 1;      // DNF below classified finishers
        return 0;                             // Classified finishers
    };
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        int ga = rankGroup(a), gb = rankGroup(b);
        if (ga != gb) return ga < gb;
        if (ga != 0) {
            double progA = cars[a].timing.raceProgress(), progB = cars[b].timing.raceProgress();
            return progA == progB ? a < b : progA > progB;
        }
        bool finA = std::isfinite(finishTimes[a]), finB = std::isfinite(finishTimes[b]);
        if (finA != finB) return finA;
        if (finA && finB) {
            if (cars[a].timing.completedLaps != cars[b].timing.completedLaps)
                return cars[a].timing.completedLaps > cars[b].timing.completedLaps;
            return effectiveTime(a) < effectiveTime(b);
        }
        return cars[a].timing.raceProgress() > cars[b].timing.raceProgress();
    });
    return order;
}

