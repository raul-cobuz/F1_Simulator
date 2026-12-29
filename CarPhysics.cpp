#include "Game.hpp"

float surfaceGrip(const TireCompoundInfo& tire, float wetness) {
    constexpr std::array<float, 5> water{{0.0f, 0.10f, 0.35f, 0.60f, 1.0f}};
    for (size_t i = 1; i < water.size(); ++i) {
        if (wetness <= water[i]) {
            float t = glm::smoothstep(water[i - 1], water[i], wetness);
            return glm::mix(tire.grip[i - 1], tire.grip[i], t);
        }
    }
    return tire.grip.back();
}

float groundSpeed(const CarState& car) {
    return car.manual ? glm::length(glm::vec2(car.velocity.x, car.velocity.z)) : std::abs(car.speed);
}

bool isPlayerControlledCar(const CarState& car) {
    if (car.manual) return true;
    if (phase == SessionPhase::Practice) {
        return driveMode && (&car == &cars[focusedCar]);
    }
    return &car == &cars[selectedDriver];
}

bool hasPuncture(const CarState& car) {
    return std::any_of(car.tires.begin(), car.tires.end(), [](const TireState& t) { return t.carcassDamage >= 1.f; });
}

bool needsDamageService(const CarState& car) {
    return car.frontWingDamage >= .45f || std::any_of(car.tires.begin(), car.tires.end(),
        [](const TireState& t) { return t.carcassDamage >= .70f; });
}

// Contact offsets are in unscaled car coordinates (+X nose, +Z right).
static void impactDamage(CarState& car, const glm::vec3& forward, glm::vec3 offset, float closingSpeed) {
    DamageMode effMode = isPlayerControlledCar(car) ? damageMode : DamageMode::UltraRealistic;
    if (effMode == DamageMode::Off) return;
    float threshold = 4.0f;
    float dmgScale = 1.0f;
    float tireScale = 1.0f;
    float maxCarcass = 1.0f;
    if (effMode == DamageMode::Low) {
        threshold = 12.0f;
        dmgScale = 0.30f;
        tireScale = 0.25f;
        maxCarcass = 0.55f;
    } else if (effMode == DamageMode::Medium) {
        threshold = 7.5f;
        dmgScale = 0.60f;
        tireScale = 0.55f;
        maxCarcass = 1.0f;
    }
    if (closingSpeed <= threshold) return;
    float rawSeverity = (closingSpeed - threshold) / 22.f;
    float severity = rawSeverity * dmgScale;
    float x = glm::dot(offset, forward);
    float z = glm::dot(offset, glm::vec3(-forward.z, 0, forward.x));
    float nose = glm::smoothstep(.7f, 1.95f, x);
    bool hadPuncture = hasPuncture(car);
    float oldWing = car.frontWingDamage;
    car.frontWingDamage = std::min(1.f, oldWing + severity * nose);
    car.floorDamage = std::min(1.f, car.floorDamage + severity * (.23f + .27f * (1.f - nose)));
    for (size_t w = 0; w < car.tires.size(); ++w) {
        const auto& hub = coords.wheelCenters[w];
        float distance = glm::length(glm::vec2(x - hub.x, z - hub.z));
        float exposure = 1.f - glm::smoothstep(.35f, 1.65f, distance);
        auto& damage = car.tires[w].carcassDamage;
        damage = std::min(maxCarcass, damage + 1.35f * rawSeverity * tireScale * exposure);
    }
    if (&car == &cars[focusedCar]) {
        const char* message = !hadPuncture && hasPuncture(car) ? "Puncture. Slow down and box for tyres (F3 to fast-forward to pits)." :
            oldWing < 1.f && car.frontWingDamage >= 1.f ? "Front wing gone. Box for a replacement (F3 to fast-forward to pits)." :
            closingSpeed >= 12.f ? "Contact. Check the damage readout." : nullptr;
        if (message) radioChannel.queue(RadioTopic::Damage, message, 0);
    }
}

float aerodynamicDrag(float speed, bool drsActive) {
    return 0.001f * speed * speed * (drsActive ? DRS_DRAG_FACTOR : 1.0f);
}

GarageSetup clampGarageSetup(const GarageSetup& setup) {
    GarageSetup out = setup;
    out.frontWing = glm::clamp(out.frontWing, 1.0f, 50.0f);
    out.rearWing = glm::clamp(out.rearWing, 1.0f, 50.0f);
    out.brakeBias = glm::clamp(out.brakeBias, 50.0f, 66.0f);
    out.frontTyrePsi = glm::clamp(out.frontTyrePsi, 21.0f, 25.0f);
    out.rearTyrePsi = glm::clamp(out.rearTyrePsi, 19.5f, 23.5f);
    out.suspensionStiffness = glm::clamp(out.suspensionStiffness, 1.0f, 10.0f);
    out.differentialLock = glm::clamp(out.differentialLock, 50.0f, 100.0f);
    return out;
}

GarageSetup presetGarageSetup(SetupPreset preset) {
    switch (preset) {
        case SetupPreset::MonzaLowDrag:
            return {8.0f, 6.0f, 57.5f, 23.8f, 22.3f, 4.2f, 72.0f};
        case SetupPreset::HighDownforce:
            return {40.0f, 42.0f, 54.0f, 21.8f, 20.3f, 3.5f, 55.0f};
        case SetupPreset::Balanced:
        default:
            return GarageSetup{};
    }
}

float setupDragMultiplier(const GarageSetup& setup) {
    GarageSetup s = clampGarageSetup(setup);
    float wingDelta = ((s.frontWing - 20.0f) * 0.40f + (s.rearWing - 20.0f) * 0.60f) / 30.0f;
    return glm::clamp(1.0f + 0.28f * wingDelta, 0.78f, 1.32f);
}

std::array<float, 2> setupAeroGripMultipliers(const GarageSetup& setup, float aeroLoad) {
    GarageSetup s = clampGarageSetup(setup);
    float load = glm::clamp(aeroLoad, 0.0f, 1.0f);
    float frontDelta = (s.frontWing - 20.0f) / 30.0f;
    float rearDelta = (s.rearWing - 20.0f) / 30.0f;
    return {
        glm::clamp(1.0f + load * 0.16f * frontDelta, 0.85f, 1.22f),
        glm::clamp(1.0f + load * 0.16f * rearDelta, 0.85f, 1.22f)
    };
}

BrakeSetupEffects setupBrakeEffects(const GarageSetup& setup) {
    GarageSetup s = clampGarageSetup(setup);
    float biasDelta = (s.brakeBias - 56.0f) / 10.0f;
    BrakeSetupEffects fx;
    fx.capacityMult = glm::clamp(1.0f - 0.08f * biasDelta * biasDelta, 0.90f, 1.02f);
    fx.frontLockScale = glm::clamp(1.0f + 0.55f * biasDelta, 0.55f, 1.60f);
    fx.rearLockScale = glm::clamp(1.0f - 0.50f * biasDelta, 0.45f, 1.55f);
    return fx;
}

TyrePressureEffects setupTyrePressureEffects(float psi, bool front) {
    float baseline = front ? 23.0f : 21.5f;
    float clamped = glm::clamp(psi, baseline - 2.0f, baseline + 2.0f);
    float delta = (clamped - baseline) / 2.0f; // -1 (low PSI) to +1 (high PSI)
    TyrePressureEffects fx;
    fx.gripMult = glm::clamp(1.0f - 0.045f * delta, 0.94f, 1.06f);
    fx.heatRateMult = glm::clamp(1.0f - 0.14f * delta, 0.82f, 1.18f);
    fx.wearMult = glm::clamp(1.0f - 0.10f * delta, 0.86f, 1.14f);
    fx.rollingDragDelta = -0.18f * delta; // Lower PSI increases rolling drag; higher PSI reduces it.
    return fx;
}

SuspensionEffects setupSuspensionEffects(const GarageSetup& setup) {
    GarageSetup s = clampGarageSetup(setup);
    float delta = (s.suspensionStiffness - 5.5f) / 4.5f; // -1 (soft) to +1 (stiff)
    SuspensionEffects fx;
    fx.responseMult = glm::clamp(1.0f + 0.22f * delta, 0.78f, 1.22f);
    fx.kerbGripBonus = glm::clamp(-0.08f * delta, -0.08f, 0.08f);
    fx.rollMult = glm::clamp(1.0f - 0.35f * delta, 0.65f, 1.35f);
    fx.kerbBumpMult = glm::clamp(1.0f + 0.35f * delta, 0.65f, 1.35f);
    return fx;
}

DifferentialEffects setupDifferentialEffects(const GarageSetup& setup) {
    GarageSetup s = clampGarageSetup(setup);
    float delta = (s.differentialLock - 65.0f) / 35.0f; // -0.43 (open) to +1.0 (locked)
    DifferentialEffects fx;
    fx.tractionMult = glm::clamp(1.0f + 0.12f * delta, 0.92f, 1.14f);
    fx.exitSlipMult = glm::clamp(1.0f + 0.25f * delta, 0.86f, 1.28f);
    fx.turnInMult = glm::clamp(1.0f - 0.05f * delta, 0.94f, 1.04f);
    return fx;
}

float estimatedTopSpeedKmh(const GarageSetup& setup, bool drsActive) {
    float dragMult = setupDragMultiplier(setup);
    float speedMs = DRIVE_MAX_SPEED / std::sqrt(dragMult);
    if (drsActive) speedMs /= std::sqrt(DRS_DRAG_FACTOR);
    // Display scaled to realistic F1 Monza speed-trap km/h (~330-355 km/h).
    return speedMs * 3.6f;
}

float deploymentFraction(CarState& car, bool requested, float dt) {
    float used = requested ? std::min(car.rules.battery, ERS_DRAIN_PER_SECOND * dt) : 0.0f;
    car.rules.battery -= used;
    car.rules.boosting = used > 0.0f;
    return used / (ERS_DRAIN_PER_SECOND * dt);
}

void recoverEnergy(CarState& car, float speedLost) {
    float harvest = engineModeInfo(car.engineMode).harvestMult;
    car.rules.battery = std::min(1.0f, car.rules.battery + ERS_REGEN_PER_SPEED_LOST * harvest * std::max(0.0f, speedLost));
}

EngineMode shiftEngineMode(EngineMode mode, int step) {
    int next = glm::clamp(static_cast<int>(mode) + step, 0, ENGINE_MODE_COUNT - 1);
    return static_cast<EngineMode>(next);
}

void updateCarTransforms(CarState& state, const glm::mat4& pose, float steerAngle, const std::array<float, 4>& wheelSpin) {
    glm::mat4 carScale = glm::scale(glm::mat4(1.0f), glm::vec3(state.scale));
    state.bodyTransform = pose * carScale;

    for (int i = 0; i < 4; ++i) {
        glm::mat4 steer = i < 2
            ? glm::rotate(glm::mat4(1.0f), steerAngle, glm::vec3(0.0f, 1.0f, 0.0f))
            : glm::mat4(1.0f);
        float radiusScale = state.tires[i].carcassDamage >= 1.f ? .72f : 1.f;
        glm::vec3 hub = coords.wheelCenters[i];
        hub.y *= radiusScale;
        state.wheelTransforms[i] = pose * carScale
            * glm::translate(glm::mat4(1.0f), hub)
            * steer
            * glm::scale(glm::mat4(1), glm::vec3(1, radiusScale, 1))
            * glm::rotate(glm::mat4(1.0f), wheelSpin[i], coords.wheelAxle);
    }
}

void updateCarTransforms(CarState& state) {
    updateCarTransforms(state, state.pose, state.steerAngle, state.wheelSpin);
}

CarSnapshot captureCarSnapshot(const CarState& state) {
    return {glm::vec3(state.pose[3]), state.yaw, state.roll, state.pitch, state.steerAngle, state.wheelSpin,
            state.kerbHeight, state.kerbRoll, groundSpeed(state), state.rules.drsAngle, state.timing.raceProgress()};
}

void syncCarRenderState(CarState& state) {
    state.prev = captureCarSnapshot(state);
    state.renderPose = state.pose;
    updateCarTransforms(state);
}

void snapshotCars() {
    for (CarState& state : cars) {
        for (float& angle : state.wheelSpin) angle = wrapAngle(angle);
        state.prev = captureCarSnapshot(state);
    }
}

glm::mat4 buildCarPose(const glm::vec3& pos, float yaw, float roll, float pitch) {
    return glm::translate(glm::mat4(1.0f), pos)
         * glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f))
         * glm::rotate(glm::mat4(1.0f), roll, glm::vec3(1.0f, 0.0f, 0.0f))
         * glm::rotate(glm::mat4(1.0f), pitch, glm::vec3(0.0f, 0.0f, 1.0f));
}

void interpolateCarRenderState(CarState& state, float alpha) {
    glm::vec3 pos = glm::mix(state.prev.position, glm::vec3(state.pose[3]), alpha);
    float yaw = state.prev.yaw + wrapAngle(state.yaw - state.prev.yaw) * alpha;
    float roll = glm::mix(state.prev.roll, state.roll, alpha);
    float pitch = glm::mix(state.prev.pitch, state.pitch, alpha);
    float steer = glm::mix(state.prev.steerAngle, state.steerAngle, alpha);
    std::array<float, 4> spin;
    for (size_t wheel = 0; wheel < spin.size(); ++wheel) {
        spin[wheel] = glm::mix(state.prev.wheelSpin[wheel], state.wheelSpin[wheel], alpha);
    }
    pos.y += glm::mix(state.prev.kerbHeight, state.kerbHeight, alpha);
    roll += glm::mix(state.prev.kerbRoll, state.kerbRoll, alpha);
    state.renderPose = buildCarPose(pos, yaw, roll, pitch);
    updateCarTransforms(state, state.renderPose, steer, spin);
    state.drsTransform = state.bodyTransform * glm::translate(glm::mat4(1.0f), DRS_FLAP_HINGE)
        * glm::rotate(glm::mat4(1.0f), glm::mix(state.prev.drsAngle, state.rules.drsAngle, alpha),
                      glm::vec3(0.0f, 0.0f, 1.0f))
        * glm::translate(glm::mat4(1.0f), -DRS_FLAP_HINGE);
}

void startTimedLap(CarTiming& timing, double time) {
    timing.lapStartedAt = time;
    timing.sectorStartedAt = time;
    timing.nextSector = 0;
    timing.nextSample = 1;
    timing.lapTrace[0] = 0.0;
}

void rebaseCarTiming(CarState& car, float distance) {
    if (lapLength <= 0.0f) return;
    car.timing.splineT = static_cast<double>(wrapSplineDistance(distance)) / lapLength;
    car.timing.lapStartedAt = NO_TIME;
    car.timing.trackSpeed = 0.0;
    car.timing.continuousStep = false;
    car.rules.drsQualified = false;
    car.rules.drsAvailable = false;
    car.rules.drsActive = false;
    car.rules.drsAngle = 0.0f;
    car.rules.boosting = false;
    car.rules.slowTime = 0.0f;
    car.lapFuelNormalKg = 0.0f;
}

void sampleTireContacts(CarState& car) {
    float hint = lapLength > 0.0f
        ? wrapSplineDistance((!car.manual && car.pitRoute == PitRoute::Racing)
                             ? car.distance
                             : static_cast<float>(car.timing.splineT * lapLength))
        : -1.0f;
    for (size_t wheel = 0; wheel < car.tires.size(); ++wheel) {
        glm::vec3 position = car.pose * glm::vec4(coords.wheelCenters[wheel] * car.scale, 1.0f);
        car.tires[wheel].contact = trackSurfaceAt(position, hint);
    }
}

float surfaceGripMultiplier(TrackSurface surface, float wetness) {
    if (surface == TrackSurface::Kerb) return glm::mix(0.94f, 0.52f, wetness);
    if (surface == TrackSurface::OffTrack) return glm::mix(0.31f, 0.18f, wetness);
    return 1.0f;
}

float temperatureGrip(const TireState& tire, const TireThermalProfile& profile) {
    float temperature = glm::mix(tire.coreTemp, tire.surfaceTemp, 0.72f);
    float cold = 1.0f - glm::smoothstep(profile.optimalMin - 48.0f, profile.optimalMin, temperature);
    float hot = glm::smoothstep(profile.optimalMax, profile.optimalMax + 46.0f, temperature);
    return 1.0f - 0.43f * cold - 0.38f * hot;
}

float wheelGrip(const TireState& tire, const TireCompoundInfo& compound, float wetness) {
    float condition = (1.0f - 0.32f * glm::smoothstep(0.15f, 1.0f, tire.wear))
                    * (1.0f - 0.24f * tire.graining)
                    * (1.0f - 0.30f * tire.blistering)
                    * (1.0f - 0.32f * tire.dirt);
    return surfaceGrip(compound, wetness) * surfaceGripMultiplier(tire.contact, wetness)
         * temperatureGrip(tire, compound.thermal) * condition
         * (tire.carcassDamage >= 1.f ? .10f : 1.f - .35f*tire.carcassDamage);
}

std::array<float, 2> axleGrip(const CarState& car, float wetness) {
    const auto& compound = TIRE_COMPOUNDS[car.tireCompound];
    float aeroLoad = glm::smoothstep(4.f, 45.f, groundSpeed(car));
    float floorGrip = 1.f - .32f * aeroLoad * car.floorDamage;
    float frontAero = floorGrip * (1.f - .45f * aeroLoad * car.frontWingDamage);
    auto aeroMult = setupAeroGripMultipliers(car.setup, aeroLoad);
    auto frontPsi = setupTyrePressureEffects(car.setup.frontTyrePsi, true);
    auto rearPsi = setupTyrePressureEffects(car.setup.rearTyrePsi, false);
    auto suspFx = setupSuspensionEffects(car.setup);
    auto wheelWithKerb = [&](size_t idx) {
        float g = wheelGrip(car.tires[idx], compound, wetness);
        if (car.tires[idx].contact == TrackSurface::Kerb) g *= (1.0f + suspFx.kerbGripBonus);
        return g;
    };
    return {frontAero * aeroMult[0] * frontPsi.gripMult * (wheelWithKerb(0) + wheelWithKerb(1)) * 0.5f,
            floorGrip * aeroMult[1] * rearPsi.gripMult * (wheelWithKerb(2) + wheelWithKerb(3)) * 0.5f};
}

float tireGrip(const CarState& car, float wetness) {
    auto grip = axleGrip(car, wetness);
    return (grip[0] + grip[1]) * 0.5f;
}

float averageTireWear(const CarState& car) {
    float total = 0.0f;
    for (const TireState& tire : car.tires) total += tire.wear;
    return total / car.tires.size();
}

float surfaceRollingResistance(const CarState& car, float speed) {
    float resistance = 0.0f;
    for (const TireState& tire : car.tires) {
        if (tire.carcassDamage >= 1.f) resistance += 9.f + .20f*speed;
        if (tire.contact == TrackSurface::OffTrack) resistance += 1.6f + 0.085f * speed;
        if (tire.contact == TrackSurface::Kerb) resistance += 0.22f;
    }
    auto frontPsi = setupTyrePressureEffects(car.setup.frontTyrePsi, true);
    auto rearPsi = setupTyrePressureEffects(car.setup.rearTyrePsi, false);
    float psiDrag = 0.5f * (frontPsi.rollingDragDelta + rearPsi.rollingDragDelta);
    return std::max(0.0f, resistance / car.tires.size() + psiDrag);
}

void fitTires(CarState& car, int compoundIndex, bool preheated) {
    car.tireCompound = compoundIndex;
    const auto& profile = TIRE_COMPOUNDS[compoundIndex].thermal;
    float core = preheated ? profile.optimalMin + 6.0f : glm::mix(23.0f, profile.optimalMin, 0.43f);
    for (TireState& tire : car.tires) {
        TrackSurface contact = tire.contact;
        tire = TireState{};
        tire.contact = contact;
        tire.surfaceTemp = core + 5.0f;
        tire.coreTemp = core;
    }
}

void updateTires(CarState& car, const TireWork& work, float dt) {
    const auto& compound = TIRE_COMPOUNDS[car.tireCompound];
    const auto& profile = compound.thermal;
    float wetness = trackWetness;
    float air = glm::mix(23.0f, 18.0f, wetness);
    float asphalt = glm::mix(32.0f, 20.0f, wetness);
    float motion = glm::clamp(work.speed / CAR_SPEED, 0.0f, 1.4f);
    float longitudinal = glm::clamp(work.longitudinalLoad, -1.6f, 1.4f);
    float cornering = glm::clamp(work.lateralLoad, -1.6f, 1.6f);
    float mismatch = std::max(0.0f, 1.0f - surfaceGrip(compound, wetness));
    float kerbLeft = 0.0f, kerbRight = 0.0f;

    auto frontPsi = setupTyrePressureEffects(car.setup.frontTyrePsi, true);
    auto rearPsi = setupTyrePressureEffects(car.setup.rearTyrePsi, false);
    auto suspFx = setupSuspensionEffects(car.setup);

    for (size_t wheel = 0; wheel < car.tires.size(); ++wheel) {
        TireState& tire = car.tires[wheel];
        bool front = wheel < 2;
        bool right = wheel % 2 != 0;
        const TyrePressureEffects& psiFx = front ? frontPsi : rearPsi;
        float load = 1.0f + (front ? -0.24f : 0.24f) * longitudinal + (right ? 0.28f : -0.28f) * cornering;
        float longitudinalWork = longitudinal < 0.0f
            ? -longitudinal * (front ? 1.0f : 0.55f)
            : longitudinal * (front ? 0.18f : 1.0f);
        float slip = glm::clamp(front ? work.frontSlip : work.rearSlip, 0.0f, 2.0f);
        // Visual heat follows braking power and survives tyre changes.
        const float bias = car.setup.brakeBias * .01f;
        const float power = car.brakeTelemetry * glm::clamp(work.speed / 55.f, 0.f, 1.4f);
        const float cooling = .26f + .24f * motion + .55f * wetness;
        const float decay = std::exp(-cooling * dt);
        const float heating = power * (front ? bias : 1.f - bias) * 1.6f;
        car.brakeHeat[wheel] = glm::clamp(car.brakeHeat[wheel] * decay + heating * (1.f - decay) / cooling, 0.f, 1.f);
        bool offTrack = tire.contact == TrackSurface::OffTrack;
        if (tire.contact == TrackSurface::Kerb) (right ? kerbRight : kerbLeft) += 0.5f;

        float treadWork = load * (0.50f * std::abs(cornering) + 0.48f * longitudinalWork + 0.95f * slip);
        float heat = (profile.heatRate * motion * (6.6f + 7.0f * treadWork)
                   + (offTrack ? 0.0f : profile.dryHeat * motion * (1.0f - wetness) * (1.0f - wetness)))
                   * psiFx.heatRateMult;
        float roadExchange = (0.042f + (0.046f + 0.22f * wetness) * motion) *
                             (tire.surfaceTemp - (offTrack ? air : asphalt));
        float airExchange = (0.023f + 0.012f * motion) * (tire.surfaceTemp - air);
        float heatGradient = tire.surfaceTemp - tire.coreTemp;
        tire.surfaceTemp = glm::clamp(tire.surfaceTemp + dt * (heat - roadExchange - airExchange - 0.15f * heatGradient), air, 185.0f);
        tire.coreTemp = glm::clamp(tire.coreTemp + dt * (0.053f * heatGradient - 0.009f * (tire.coreTemp - air)), air, 185.0f);

        float cold = 1.0f - glm::smoothstep(profile.optimalMin - 34.0f, profile.optimalMin, tire.surfaceTemp);
        tire.graining = std::min(1.0f, tire.graining + dt * 0.055f * motion * cold * std::max(0.0f, treadWork - 0.42f));
        float hot = glm::smoothstep(profile.optimalMax + 6.0f, profile.optimalMax + 34.0f, tire.surfaceTemp);
        tire.heatExposure = glm::clamp(tire.heatExposure + dt * (hot > 0.05f ? hot : -0.8f), 0.0f, 12.0f);
        tire.blistering = std::min(1.0f, tire.blistering +
            dt * 0.036f * hot * motion * glm::smoothstep(3.0f, 6.0f, tire.heatExposure));
        float fuelWearScale = 1.0f + 0.18f * glm::clamp(car.fuelKg / MAX_FUEL_KG, 0.0f, 1.0f);
        float abrasion = (1.0f + 1.5f * mismatch + treadWork + 0.7f * hot + (offTrack ? 0.8f : 0.0f))
                       * fuelWearScale * psiFx.wearMult;
        tire.wear = std::min(1.0f, tire.wear + work.distance * abrasion / compound.serviceDistance);
        tire.dirt = glm::clamp(tire.dirt + dt * motion * (offTrack ? 1.4f : -(0.38f + 0.45f * wetness)), 0.0f, 1.0f);
    }

    car.kerbDistance = std::fmod(car.kerbDistance + work.distance, 1.05f);
    float vibration = std::sin(glm::two_pi<float>() * car.kerbDistance / 1.05f) * glm::smoothstep(2.0f, 12.0f, work.speed);
    car.kerbHeight = 0.013f * suspFx.kerbBumpMult * (kerbLeft + kerbRight) * vibration;
    car.kerbRoll = 0.011f * suspFx.kerbBumpMult * (kerbRight - kerbLeft) * vibration;
}

void spinWheels(CarState& car, float travelled, float frontLock, float rearLock, float powerSlip) {
    for (size_t wheel = 0; wheel < car.wheelSpin.size(); ++wheel) {
        float rotation = wheel < 2 ? 1.0f - frontLock : (1.0f + powerSlip) * (1.0f - rearLock);
        car.wheelSpin[wheel] -= rotation * travelled / (WHEEL_RADIUS * car.scale);
    }
}

bool isPitting(const CarState& car) {
    return car.pitStopActive || car.pitRoute != PitRoute::Racing || isInsidePitLane(glm::vec3(car.pose[3]));
}

bool isOnRacingSurface(const CarState& car) {
    glm::vec3 tangent;
    glm::vec3 center = samplePath(car.timing.splineT * lapLength, tangent);
    glm::vec3 pos(car.pose[3]);
    return glm::distance(glm::vec2(pos.x, pos.z), glm::vec2(center.x, center.z)) <= trackHalfWidth + 0.35f;
}

glm::vec3 resolveStaticCollisions(CarState& state, glm::vec3& position, const glm::vec3& forward) {
    const float radius = CAR_COLLISION_RADIUS * state.scale;
    glm::vec3 totalNormal(0.0f);

    float strongest = 0;
    glm::vec3 contactOffset(0);
    auto contact = [&](glm::vec3 normal, float penetration, float offset) {
        totalNormal += normal * penetration;
        float closing = -glm::dot(state.velocity, normal);
        if (closing > strongest) {
            strongest = closing;
            contactOffset = forward * offset - normal * CAR_COLLISION_RADIUS;
        }
    };

    for (int iter = 0; iter < 2; ++iter) {
        for (float offset : {-1.3f, 0.0f, 1.3f}) {
            glm::vec3 center = position + forward * (offset * state.scale);

            if (center.x < sceneMin.x + radius) {
                float pen = (sceneMin.x + radius) - center.x;
                position.x += pen;
                contact(glm::vec3(1.0f, 0.0f, 0.0f), pen, offset);
                center.x += pen;
            } else if (center.x > sceneMax.x - radius) {
                float pen = center.x - (sceneMax.x - radius);
                position.x -= pen;
                contact(glm::vec3(-1.0f, 0.0f, 0.0f), pen, offset);
                center.x -= pen;
            }
            if (center.z < sceneMin.z + radius) {
                float pen = (sceneMin.z + radius) - center.z;
                position.z += pen;
                contact(glm::vec3(0.0f, 0.0f, 1.0f), pen, offset);
                center.z += pen;
            } else if (center.z > sceneMax.z - radius) {
                float pen = center.z - (sceneMax.z - radius);
                position.z -= pen;
                contact(glm::vec3(0.0f, 0.0f, -1.0f), pen, offset);
                center.z -= pen;
            }

            for (const Aabb& box : colliders) {
                if (box.min.y > center.y + 1.8f || box.max.y < center.y + 0.1f) continue;
                float closestX = std::clamp(center.x, box.min.x, box.max.x);
                float closestZ = std::clamp(center.z, box.min.z, box.max.z);
                float dx = center.x - closestX;
                float dz = center.z - closestZ;
                float distSq = dx * dx + dz * dz;
                if (distSq >= radius * radius) continue;

                glm::vec3 normal(0.0f);
                float pen = 0.0f;
                if (distSq > 1e-8f) {
                    float dist = std::sqrt(distSq);
                    normal = glm::vec3(dx / dist, 0.0f, dz / dist);
                    pen = radius - dist;
                } else {
                    float left = center.x - box.min.x;
                    float rightDist = box.max.x - center.x;
                    float back = center.z - box.min.z;
                    float front = box.max.z - center.z;
                    float minSide = std::min(std::min(left, rightDist), std::min(back, front));
                    if (minSide == left) normal = glm::vec3(-1.0f, 0.0f, 0.0f);
                    else if (minSide == rightDist) normal = glm::vec3(1.0f, 0.0f, 0.0f);
                    else if (minSide == back) normal = glm::vec3(0.0f, 0.0f, -1.0f);
                    else normal = glm::vec3(0.0f, 0.0f, 1.0f);
                    pen = radius + minSide;
                }
                position += normal * pen;
                center += normal * pen;
                contact(normal, pen, offset);
            }
        }
    }
    impactDamage(state, forward, contactOffset, strongest);
    return totalNormal;
}

struct CarContact {
    float penetration = 0, selfOffset = 0, otherOffset = 0;
    glm::vec3 normal{0};
};

static CarContact carContact(glm::vec3 position, glm::vec3 forward, float scale,
                             glm::vec3 otherPos, glm::vec3 otherForward, float otherScale) {
    CarContact hit;
    float radius = .95f * (scale + otherScale);
    float reach = 2.25f * (scale + otherScale);
    glm::vec3 separation = position - otherPos;
    if (glm::dot(separation,separation) > reach*reach) return hit;
    for (float a : {-1.3f, 0.f, 1.3f}) {
        for (float b : {-1.3f, 0.f, 1.3f}) {
            glm::vec3 delta = separation + forward*(a*scale) - otherForward*(b*otherScale);
            delta.y = 0;
            float distance = glm::length(delta);
            if (radius-distance <= hit.penetration) continue;
            glm::vec3 normal = distance > .0001f ? delta/distance :
                (glm::length(separation) > .0001f ? glm::normalize(separation) : forward);
            hit = {radius-distance, a, b, normal};
        }
    }
    return hit;
}

static void damagePair(CarState& car, glm::vec3 forward, CarState& other, glm::vec3 otherForward,
                       const CarContact& hit, float closingSpeed) {
    impactDamage(car, forward, forward*hit.selfOffset - hit.normal*.95f, closingSpeed);
    impactDamage(other, otherForward, otherForward*hit.otherOffset + hit.normal*.95f, closingSpeed);
}

void resolveAiImpacts() {
    for (int i = 0; i < CAR_COUNT; ++i) {
        auto& car = cars[i];
        if (car.retired || car.manual || isPitting(car)) continue;
        glm::vec3 f(std::cos(car.yaw), 0, -std::sin(car.yaw));
        for (int j = i+1; j < CAR_COUNT; ++j) {
            auto& other = cars[j];
            if (other.retired || other.manual || isPitting(other)) continue;
            glm::vec3 g(std::cos(other.yaw), 0, -std::sin(other.yaw));
            auto hit = carContact(car.pose[3], f, car.scale, other.pose[3], g, other.scale);
            if (hit.penetration <= 0) continue;
            float closing = glm::dot(other.speed*g - car.speed*f, hit.normal);
            if (closing > 4.f) damagePair(car, f, other, g, hit, closing);

            // Split the overlap even if the cars are already moving apart.
            // Persist the correction in spline coordinates for the next tick.
            auto deflect = [&](CarState& c, glm::vec3 heading, glm::vec3 normal) {
                const glm::vec3 push = normal * (0.5f * hit.penetration);
                const glm::vec3 right(-heading.z, 0, heading.x);
                c.distance = wrapSplineDistance(c.distance + glm::dot(push, heading));
                c.laneNudge = glm::clamp(c.laneNudge + glm::dot(push, right), -3.5f, 3.5f);
                c.pose[3] += glm::vec4(push, 0.f);
                updateCarTransforms(c);
                if (closing > 0.f)
                    c.speed = std::max(0.f, c.speed + .5f*closing*glm::dot(normal,heading));
            };
            deflect(car, f, hit.normal);
            deflect(other, g, -hit.normal);
        }
    }
}

void resolveCarCollisions(CarState& state, glm::vec3& position, const glm::vec3& forward, float dt) {
    if (phase == SessionPhase::Qualifying) return;
    for (CarState& other : cars) {
        if (&other == &state || other.retired) continue;
        glm::vec3 otherForward(std::cos(other.yaw), 0.0f, -std::sin(other.yaw));
        glm::vec3 otherRight(std::sin(other.yaw), 0.0f, std::cos(other.yaw));
        auto hit = carContact(position, forward, state.scale, other.pose[3], otherForward, other.scale);
        float bestPen = hit.penetration;
        glm::vec3 bestNormal = hit.normal;
        if (bestPen <= 0.0f) continue;

        position += bestNormal * (bestPen * 0.7f);
        float pushSide = glm::dot(-bestNormal, otherRight);
        other.laneNudge = glm::clamp(other.laneNudge + pushSide * bestPen * 0.45f, -3.5f, 3.5f);

        glm::vec3 otherVel = carsMoving ? (otherForward * other.speed) : glm::vec3(0.0f);
        glm::vec3 relVel = state.velocity - otherVel;
        float relVn = glm::dot(relVel, bestNormal);
        if (relVn < 0.0f) {
            damagePair(state, forward, other, otherForward, hit, -relVn);
            state.velocity -= bestNormal * (relVn * 1.25f);
            state.velocity *= std::exp(-2.0f * dt);
            other.speed = std::max(0.0f, other.speed - std::min(14.0f, -relVn * 0.55f));
            other.laneNudge = glm::clamp(other.laneNudge + pushSide * std::clamp(-relVn * 0.08f, 0.15f, 1.6f), -3.5f, 3.5f);
        }
    }
}

float remainingLongitudinalGrip(float lateralAcceleration, float grip) {
    float load = glm::clamp(std::abs(lateralAcceleration) / (DRIVE_LATERAL_LIMIT * grip), 0.0f, 1.0f);
    return std::sqrt(std::max(0.10f, 1.0f - load * load));
}

int gearForSpeed(float speed) {
    float absSpeed = std::max(0.0f, speed);
    for (int g = 1; g <= GEAR_COUNT; ++g) {
        if (absSpeed <= GEAR_REDLINE_SPEED[g - 1] * (ENGINE_SHIFT_RPM / ENGINE_REDLINE_RPM)) {
            return g;
        }
    }
    return GEAR_COUNT;
}

float wheelRpmForSpeed(float speed, int gear) {
    if (gear >= 1 && gear <= GEAR_COUNT) {
        float ratioRpm = (std::max(0.0f, speed) / GEAR_REDLINE_SPEED[gear - 1]) * ENGINE_REDLINE_RPM;
        return glm::clamp(ratioRpm, ENGINE_IDLE_RPM, ENGINE_REDLINE_RPM + 120.0f);
    }
    if (gear == -1) {
        float revRpm = (std::abs(speed) / DRIVE_REVERSE_SPEED) * 9200.0f;
        return glm::clamp(revRpm, ENGINE_IDLE_RPM, 9500.0f);
    }
    return ENGINE_IDLE_RPM;
}

float engineTorqueFactor(float rpm) {
    if (rpm >= ENGINE_REDLINE_RPM) return 0.0f;
    if (rpm <= ENGINE_IDLE_RPM) return 0.52f;
    if (rpm < 6000.0f) return glm::mix(0.52f, 0.80f, (rpm - ENGINE_IDLE_RPM) / (6000.0f - ENGINE_IDLE_RPM));
    if (rpm < 9000.0f) return glm::mix(0.80f, 0.96f, (rpm - 6000.0f) / 3000.0f);
    if (rpm < 10500.0f) return glm::mix(0.96f, 1.05f, (rpm - 9000.0f) / 1500.0f);
    if (rpm < ENGINE_SHIFT_RPM) return glm::mix(1.05f, 1.00f, (rpm - 10500.0f) / (ENGINE_SHIFT_RPM - 10500.0f));
    return glm::mix(1.00f, 0.72f, (rpm - ENGINE_SHIFT_RPM) / (ENGINE_REDLINE_RPM - ENGINE_SHIFT_RPM));
}

float gearWheelAccel(int gear, float rpm) {
    if (gear < 1 || gear > GEAR_COUNT) return 0.0f;
    float ratioAdv = GEAR_REDLINE_SPEED[GEAR_COUNT - 1] / GEAR_REDLINE_SPEED[gear - 1];
    return BASE_WHEEL_ACCEL * engineTorqueFactor(rpm) * (0.62f + 0.38f * ratioAdv);
}

float fuelMassFactor(float fuelKg) {
    float clamped = glm::clamp(fuelKg, 0.0f, MAX_FUEL_KG);
    return DRY_CAR_MASS_KG / (DRY_CAR_MASS_KG + clamped);
}

float fuelPaceFactor(float fuelKg) {
    // Full 110 kg fuel load slows pace by ~3.6% (~3.5s/lap at Monza), matching real F1 (~0.03s/kg/lap).
    return glm::mix(1.0f, fuelMassFactor(fuelKg), 0.30f);
}

float shiftLightsFraction(float rpm) {
    constexpr float startRpm = 7800.0f;
    if (rpm <= startRpm) return 0.0f;
    return (rpm - startRpm) / (ENGINE_SHIFT_RPM - startRpm);
}

float startingFuelForSession(SessionPhase sessionPhase, int laps) {
    if (sessionPhase == SessionPhase::Qualifying) return QUALI_FUEL_KG;
    if (sessionPhase == SessionPhase::Practice) return PRACTICE_FUEL_KG;
    return glm::clamp(laps * nominalFuelPerLap() + 1.5f, 6.0f, MAX_FUEL_KG);
}

float nominalFuelPerLap() {
    // Calibrated at Monza (5.79 km); shorter / longer circuits scale with distance,
    // floored because slow street circuits spend longer per metre on the throttle.
    if (lapLength <= 0.0f) return FUEL_KG_PER_LAP;
    return FUEL_KG_PER_LAP * glm::clamp(lapLength / 5793.0f, 0.65f, 1.25f);
}

float raceFuelLoadKg(int laps, FuelLoad load) {
    float standard = startingFuelForSession(SessionPhase::Racing, laps);
    float perLap = nominalFuelPerLap();
    // Light: ~22% under nominal (lighter car off the line, requires Save mode on straights).
    // Heavy: an extra lap of margin for pushing, paid for with mass.
    float kg = load == FuelLoad::Light ? laps * perLap * 0.78f
             : load == FuelLoad::Heavy ? standard + perLap
                                       : standard;
    return glm::clamp(kg, 6.0f, MAX_FUEL_KG);
}

float carFuelPerLap(const CarState& car) {
    float nominal = nominalFuelPerLap();
    if (car.fuelPerLapEstimate <= 0.0f) return nominal;
    // Trust the measured lap, but never let a single slow (pit / SC) lap distort it wildly.
    return glm::clamp(car.fuelPerLapEstimate, 0.6f * nominal, 1.4f * nominal);
}

bool requestUpshift(CarState& car) {
    if (car.gear >= GEAR_COUNT) return false;
    if (car.gear < 0) {
        car.gear = 0;
        return true;
    }
    if (car.gear == 0) {
        car.gear = 1;
        car.shiftTimer = SHIFT_CUT_DURATION * 0.5f;
        return true;
    }
    ++car.gear;
    car.shiftTimer = SHIFT_CUT_DURATION;
    return true;
}

bool requestDownshift(CarState& car) {
    if (car.gear <= -1) return false;
    if (car.gear > 1) {
        // F1 gearbox over-rev protection: block downshift if lower gear would exceed redline.
        if (wheelRpmForSpeed(car.speed, car.gear - 1) > ENGINE_REDLINE_RPM - 100.0f) return false;
        --car.gear;
        car.shiftTimer = SHIFT_CUT_DURATION * 0.6f;
        return true;
    }
    if (std::abs(car.speed) > 1.8f) return false;
    --car.gear; // 1 -> 0 (N) -> -1 (R)
    return true;
}

void burnFuel(CarState& car, float throttle, float rpm, float dt) {
    if (dt <= 0.0f || car.fuelKg <= 0.0f) return;
    float rpmFrac = glm::clamp(rpm / ENGINE_REDLINE_RPM, 0.25f, 1.0f);
    float fuelMult = engineModeInfo(car.engineMode).fuelMult;
    float throttlePart = 0.0245f * glm::clamp(throttle, 0.0f, 1.0f) * rpmFrac;
    float kgPerSec = 0.0022f + throttlePart * fuelMult;
    float used = std::min(car.fuelKg, kgPerSec * dt);
    car.fuelKg = std::max(0.0f, car.fuelKg - used);
    car.lapFuelNormalKg += (0.0022f + throttlePart) * dt;
    if (&car == &cars[focusedCar] && phase == SessionPhase::Racing) {
        float lapsLeft = car.fuelKg / carFuelPerLap(car);
        if (!car.lowFuelWarned && lapsLeft < 2.0f) {
            car.lowFuelWarned = true;
            radioChannel.queue(RadioTopic::Fuel, "Low fuel warning. Under two laps of fuel remaining. Switch to SAVE (7) and lift and coast.", 8.0);
        } else if (!car.criticalFuelWarned && lapsLeft < 0.5f) {
            car.criticalFuelWarned = true;
            radioChannel.queue(RadioTopic::Fuel, "Critical fuel! Less than half a lap left.", 8.0);
        } else if (car.timing.completedLaps >= 1 && car.fuelKg > 0.01f && raceTime - car.fuelAdviceAt >= 35.0) {
            float margin = fuelLapsMargin(car);
            if (margin < -0.15f && car.engineMode != EngineMode::Save) {
                car.fuelAdviceAt = raceTime;
                radioChannel.queue(RadioTopic::Fuel, "Fuel target is negative. Switch to SAVE mode (7) to make the finish.", 10.0);
            } else if (margin > 1.0f && car.engineMode == EngineMode::Save) {
                car.fuelAdviceAt = raceTime;
                radioChannel.queue(RadioTopic::Fuel, "Fuel margin healthy. Safe to return to NORMAL (8) or PUSH (9).", 10.0);
            }
        }
    }
}

void updateManualCar(CarState& state, float dt) {
    if (!carsMoving || dt <= 0.0f || state.retired) return;

    if (state.pitStopActive) {
        state.gear = 1;
        state.rpm = ENGINE_IDLE_RPM;
        updateCarPitStop(state, dt);
        return;
    }
    state.pitStopCooldown = std::max(0.0f, state.pitStopCooldown - dt);
    state.shiftTimer = std::max(0.0f, state.shiftTimer - dt);

    if (pitAssistMode == PitAssistMode::Assisted && state.pitRoute != PitRoute::Racing) {
        sampleTireContacts(state);
        updateAiPitRoute(focusedCar, dt);
        return;
    }
    if (pitAssistMode == PitAssistMode::Manual && state.pitRoute != PitRoute::Racing) {
        state.pitRoute = PitRoute::Racing;
        glm::vec3 fwd(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
        state.velocity = fwd * state.speed;
        state.gear = std::max(1, gearForSpeed(state.speed));
        state.rpm = wheelRpmForSpeed(state.speed, state.gear);
    }

    glm::vec3 currentPos(state.pose[3]);
    if (pitAssistMode == PitAssistMode::Assisted && !pitEntryClosed() && state.pitStopCooldown <= 0.0f) {
        bool atEntryGate = state.boxRequested &&
                           currentPos.x >= -146.0f && currentPos.x <= -116.0f &&
                           std::abs(currentPos.z - 40.0f) < 12.5f;
        bool droveIntoLane = isInsidePitLane(currentPos) &&
                             currentPos.x < pitStations[state.pitStation].x - 5.0f;
        if (atEntryGate || droveIntoLane) {
            state.pitRoute = PitRoute::Entering;
            state.pitEntryPos = currentPos;
            state.rules.drsActive = false;
            state.rules.boosting = false;
            state.speed = std::min(groundSpeed(state), droveIntoLane ? (PIT_SPEED_LIMIT - 0.35f) : groundSpeed(state));
            sampleTireContacts(state);
            updateAiPitRoute(focusedCar, dt);
            return;
        }
    }

    if (isInsidePitBox(currentPos, state.pitStation) && std::abs(state.speed) < 7.5f &&
        state.pitStopCooldown <= 0.0f && servicingCarAtStation(state.pitStation) < 0) {
        startPitStop(focusedCar, false);
        return;
    }

    state.brakeTelemetry = 0;
    sampleTireContacts(state);
    auto [frontGrip, rearGrip] = axleGrip(state, trackWetness);
    float grip = (frontGrip + rearGrip) * 0.5f;
    float massFactor = fuelMassFactor(state.fuelKg);
    float brakeMassScale = glm::mix(1.0f, massFactor, 0.75f);
    float cornerMassScale = glm::mix(1.0f, massFactor, 0.70f);

    float throttleInput = std::max(gamepad.isKeyDown(InputAction::Throttle) ? 1.0f : 0.0f,
                                   gamepad.useGamepad() ? gamepad.throttle : 0.0f);
    float brakeInput = std::max(gamepad.isKeyDown(InputAction::Brake) ? 1.0f : 0.0f,
                                gamepad.useGamepad() ? gamepad.brake : 0.0f);
    bool wDown = throttleInput > 0.02f;
    bool sDown = brakeInput > 0.02f;
    bool handbrake = gamepad.isKeyDown(InputAction::Handbrake) || (gamepad.useGamepad() && gamepad.handbrake);
    bool pitLane = isInsidePitLane(currentPos);
    float pitApproachDistance = lapLength > 0.0f
        ? static_cast<float>(forwardLapGap(state.timing.splineT, nearestSplineDistance({-138.0f, 0.0f, 40.0f}) / lapLength) * lapLength)
        : std::numeric_limits<float>::max();
    bool approachingAssistedPit = (pitAssistMode == PitAssistMode::Assisted) &&
                                  state.boxRequested && !pitEntryClosed() && !pitLane && pitApproachDistance < 175.0f;
    if (state.rules.drsActive && (sDown || handbrake || approachingAssistedPit || !drsAllowed(state))) state.rules.drsActive = false;
    float dragMult = setupDragMultiplier(state.setup);
    BrakeSetupEffects brakeFx = setupBrakeEffects(state.setup);
    SuspensionEffects suspFx = setupSuspensionEffects(state.setup);
    DifferentialEffects diffFx = setupDifferentialEffects(state.setup);
    float maxDriveSpeed = DRIVE_MAX_SPEED * std::sqrt(grip) * fuelPaceFactor(state.fuelKg) / std::sqrt(dragMult);
    const EngineModeInfo& engineFx = engineModeInfo(state.engineMode);
    maxDriveSpeed *= engineFx.topSpeedMult;
    if (state.rules.drsActive) maxDriveSpeed /= std::sqrt(DRS_DRAG_FACTOR);
    if (hasPuncture(state)) maxDriveSpeed = std::min(maxDriveSpeed, 18.f);
    float kbSteer = (gamepad.isKeyDown(InputAction::SteerLeft) ? 1.0f : 0.0f) -
                    (gamepad.isKeyDown(InputAction::SteerRight) ? 1.0f : 0.0f);
    float gpSteer = gamepad.useGamepad() ? gamepad.steer : 0.0f;
    float steerInput = std::abs(gpSteer) > 1e-4f ? gpSteer : kbSteer;

    glm::vec3 oldForward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
    glm::vec3 oldRight(std::sin(state.yaw), 0.0f, std::cos(state.yaw));
    float prevForwardSpeed = glm::dot(state.velocity, oldForward);
    float forwardSpeed = prevForwardSpeed;
    float lateralSpeed = glm::dot(state.velocity, oldRight);
    float drag = aerodynamicDrag(prevForwardSpeed, state.rules.drsActive) * dragMult * (1.f + .35f * state.floorDamage);
    float wheelbase = std::max(0.1f, std::abs(coords.wheelCenters[0].x - coords.wheelCenters[2].x)) * state.scale;
    float lateralDemand = prevForwardSpeed * prevForwardSpeed * std::tan(state.steerAngle) / wheelbase;
    float brakeCapacity = DRIVE_BRAKE * brakeFx.capacityMult * grip * brakeMassScale * remainingLongitudinalGrip(lateralDemand, frontGrip);
    float driveCapacity = DRIVE_TRACTION_LIMIT * diffFx.tractionMult * rearGrip * remainingLongitudinalGrip(lateralDemand, rearGrip);

    // Automatic gearbox shifting (Manual mode leaves gear selection to Up/Down or ./, keys).
    if (gearboxMode == GearboxMode::Automatic) {
        if (wDown && !sDown && state.gear <= 0 && forwardSpeed >= -0.3f) {
            state.gear = 1;
            state.shiftTimer = SHIFT_CUT_DURATION * 0.5f;
        } else if (sDown && !wDown && forwardSpeed <= 0.3f && state.reverseArmed && state.gear >= 0) {
            state.gear = -1;
        } else if (state.gear >= 1) {
            float curWheelRpm = wheelRpmForSpeed(forwardSpeed, state.gear);
            if (state.gear < GEAR_COUNT && wDown && !sDown && curWheelRpm >= ENGINE_SHIFT_RPM && state.shiftTimer <= 0.0f) {
                ++state.gear;
                state.shiftTimer = SHIFT_CUT_DURATION;
            } else if (state.gear > 1 && curWheelRpm < ENGINE_DOWNSHIFT_RPM &&
                       wheelRpmForSpeed(forwardSpeed, state.gear - 1) < ENGINE_SHIFT_RPM - 400.0f &&
                       state.shiftTimer <= 0.0f) {
                --state.gear;
                state.shiftTimer = SHIFT_CUT_DURATION * 0.6f;
            }
        }
    }

    // Engine RPM from wheel speed & gear ratio (or free-rev in Neutral).
    if (state.gear == 0) {
        float targetRpm = (wDown && state.fuelKg > 0.0f) ? ENGINE_REDLINE_RPM : ENGINE_IDLE_RPM;
        state.rpm += (targetRpm - state.rpm) * (1.0f - std::exp(-dt * (wDown ? 6.0f : 3.5f)));
    } else {
        float wheelRpm = wheelRpmForSpeed(forwardSpeed, state.gear);
        // Clutch slip floor at low speed in 1st gear when applying throttle.
        if (state.gear == 1 && wDown && forwardSpeed < 5.0f && state.fuelKg > 0.0f) {
            wheelRpm = std::max(wheelRpm, glm::mix(7200.0f, wheelRpm, glm::clamp(forwardSpeed / 5.0f, 0.0f, 1.0f)));
        }
        state.rpm += (wheelRpm - state.rpm) * (1.0f - std::exp(-dt * 28.0f));
    }

    bool hasFuel = state.fuelKg > 0.0f;
    bool ersPressed = gamepad.isKeyDown(InputAction::Ers) || (gamepad.useGamepad() && gamepad.ersBoost);
    float boost = deploymentFraction(state, ersPressed && wDown && !sDown &&
        !handbrake && !pitLane && !isYellow(state) && state.gear >= 1 && hasFuel &&
        forwardSpeed >= 0.0f && forwardSpeed < maxDriveSpeed, dt);

    float driveSlip = 0.0f;
    float frontLock = 0.0f;
    float rearLock = handbrake ? 0.94f : 0.0f;
    float appliedThrottle = 0.0f;

    if (wDown && !sDown) {
        if (forwardSpeed < 0.0f && (gearboxMode == GearboxMode::Automatic || state.gear >= 1)) {
            // Brake the backward motion so the automatic gearbox can select first.
            forwardSpeed = std::min(0.0f, forwardSpeed + brakeCapacity * dt);
        } else if (state.gear == -1) {
            // Manual reverse drive with W while Reverse gear is engaged.
            if (forwardSpeed > 0.3f) {
                forwardSpeed = std::max(0.0f, forwardSpeed - brakeCapacity * dt);
            } else if (hasFuel) {
                appliedThrottle = 0.65f;
                forwardSpeed -= std::min(DRIVE_REVERSE_ACCEL * massFactor, driveCapacity) * dt;
            }
        } else if (state.gear == 0) {
            // Neutral: rev engine freely, coast on aero + rolling drag.
            appliedThrottle = hasFuel ? 0.45f : 0.0f;
            float coastLoss = (DRIVE_DRAG * 0.45f + drag) * dt;
            forwardSpeed = std::abs(forwardSpeed) <= coastLoss ? 0.0f : forwardSpeed - std::copysign(coastLoss, forwardSpeed);
        } else {
            float launchProgress = (phase == SessionPhase::Racing && launchEvaluated && raceTime >= launchTime && raceTime - launchTime < 1.6)
                ? static_cast<float>((raceTime - launchTime) / 1.6) : 1.0f;
            float launch = launchProgress < 1.0f ? glm::mix(launchQuality, 1.0f, launchProgress) : 1.0f;
            float extraSpin = launchProgress < 1.0f ? launchWheelspin * (1.0f - launchProgress) : 0.0f;
            bool shiftCut = state.shiftTimer > 0.0f;
            float engineAccel = (!shiftCut && hasFuel && forwardSpeed < maxDriveSpeed)
                ? gearWheelAccel(state.gear, state.rpm) * throttleInput * launch * massFactor * engineFx.powerMult : 0.0f;
            float ersAccel = (!shiftCut && hasFuel) ? ERS_ACCEL * boost * massFactor : 0.0f;
            float requested = engineAccel + ersAccel;
            appliedThrottle = (!shiftCut && hasFuel) ? throttleInput : 0.0f;
            float tcStrength = tractionControl == TractionControl::Full ? 1.0f
                             : tractionControl == TractionControl::Medium ? 0.62f : 0.0f;
            float applied = glm::mix(requested, std::min(requested, driveCapacity), tcStrength);
            float diffExitScale = glm::mix(1.0f, diffFx.exitSlipMult, glm::clamp(std::abs(lateralDemand) / 14.0f, 0.0f, 1.0f));
            driveSlip = (1.4f * std::max(0.0f, applied - driveCapacity) / std::max(3.0f, requested)) * diffExitScale
                      + extraSpin * (1.0f - 0.65f * tcStrength);
            float driveAccel = std::min(applied, driveCapacity) * (1.0f - 0.30f * glm::smoothstep(0.0f, 1.2f, driveSlip));
            forwardSpeed = std::max(0.0f, forwardSpeed + (driveAccel - drag) * dt);
        }
        state.reverseArmed = false;
        state.reverseHoldTime = 0.0f;
    } else if (sDown && !wDown) {
        if (forwardSpeed > 0.3f) {
            float requestedBrake = DRIVE_BRAKE * brakeInput;
            float overload = glm::clamp((requestedBrake - brakeCapacity) / (0.62f * DRIVE_BRAKE), 0.0f, 1.0f);
            float rawLock = absEnabled ? 0.0f : overload * glm::smoothstep(1.0f, 5.0f, forwardSpeed);
            frontLock = glm::clamp(rawLock * brakeFx.frontLockScale, 0.0f, 1.0f);
            rearLock = std::max(rearLock, glm::clamp(0.78f * rawLock * brakeFx.rearLockScale, 0.0f, 1.0f));
            float lockLoss = std::max(frontLock, 0.85f * rearLock);
            float deceleration = std::min(requestedBrake * brakeMassScale, brakeCapacity) * (1.0f - 0.30f * lockLoss);
            forwardSpeed = std::max(0.0f, forwardSpeed - deceleration * dt);
            state.reverseArmed = false;
            state.reverseHoldTime = 0.0f;
        } else if (gearboxMode == GearboxMode::Manual && state.gear != -1) {
            forwardSpeed = 0.0f;
        } else if (!state.reverseArmed) {
            forwardSpeed = 0.0f;
            state.reverseHoldTime += dt;
            if (state.reverseHoldTime >= REVERSE_ENGAGE_DELAY) {
                state.reverseArmed = true;
            }
        } else if (hasFuel) {
            if (gearboxMode == GearboxMode::Automatic) state.gear = -1;
            appliedThrottle = 0.55f;
            forwardSpeed -= std::min(DRIVE_REVERSE_ACCEL * massFactor, driveCapacity) * dt;
        }
    } else {
        float engineBrake = state.gear >= 1
            ? (1.6f + 2.4f * glm::clamp(state.rpm / ENGINE_REDLINE_RPM, 0.0f, 1.0f)) * massFactor
            : DRIVE_DRAG * 0.45f;
        float coastLoss = (engineBrake + drag) * dt;
        forwardSpeed = std::abs(forwardSpeed) <= coastLoss ? 0.0f : forwardSpeed - std::copysign(coastLoss, forwardSpeed);
        if (std::abs(forwardSpeed) <= 0.3f) {
            state.reverseArmed = true;
            state.reverseHoldTime = 0.0f;
        } else {
            state.reverseArmed = false;
            state.reverseHoldTime = 0.0f;
        }
    }

    state.brakeTelemetry = glm::clamp((prevForwardSpeed - forwardSpeed) / (DRIVE_BRAKE * dt), 0.f, 1.f);
    if (!sDown || wDown || prevForwardSpeed <= .3f) state.brakeTelemetry = 0;
    burnFuel(state, appliedThrottle, state.rpm, dt);

    if (sDown && !wDown) recoverEnergy(state, prevForwardSpeed - std::max(0.0f, forwardSpeed));

    if (handbrake) {
        float hbDrag = DRIVE_HANDBRAKE_DRAG * rearGrip * dt;
        state.brakeTelemetry = std::clamp(state.brakeTelemetry + hbDrag / (DRIVE_BRAKE * dt), 0.f, 1.f);
        forwardSpeed = std::abs(forwardSpeed) <= hbDrag ? 0.0f : forwardSpeed - std::copysign(hbDrag, forwardSpeed);
    }

    float rollingLoss = surfaceRollingResistance(state, std::abs(forwardSpeed)) * dt;
    forwardSpeed = std::copysign(std::max(0.0f, std::abs(forwardSpeed) - rollingLoss), forwardSpeed);

    // At speeds above the current limit, let forces decelerate the car.
    float gearCeiling = (state.gear >= 1 && state.gear <= GEAR_COUNT)
        ? GEAR_REDLINE_SPEED[state.gear - 1] * 1.02f : maxDriveSpeed;
    float speedLimit = std::max(std::min(maxDriveSpeed, gearCeiling), prevForwardSpeed);
    forwardSpeed = std::clamp(forwardSpeed, -DRIVE_REVERSE_SPEED, speedLimit);
    // Yellow flag & Safety Car / VSC automatic caution slowdown & no-overtaking protection.
    bool localYellow = phase != SessionPhase::Qualifying && !pitLane && isYellow(state);
    if ((neutralised() || localYellow) && !pitLane && forwardSpeed > 0.0f) {
        float cautionTarget = maxDriveSpeed;
        if (neutralised()) {
            cautionTarget = std::min(cautionTarget, control.limits[focusedCar]);
        }
        if (localYellow) {
            cautionTarget = std::min(cautionTarget, 0.76f * DRIVE_MAX_SPEED * std::sqrt(grip));
        }
        const CarState* ahead = yellowCarAhead(state);
        double yellowGap = ahead
            ? forwardLapGap(state.timing.splineT, ahead->timing.splineT) * lapLength
            : NO_TIME;
        float aheadSpd = 0.0f;
        if (ahead && yellowGap < 75.0) {
            double trkSpd = ahead->timing.trackSpeed > 1.0 ? ahead->timing.trackSpeed : groundSpeed(*ahead);
            aheadSpd = std::max(6.0f, static_cast<float>(std::min(trkSpd, static_cast<double>(groundSpeed(*ahead)))));
            float clearance = static_cast<float>(std::max(0.0, yellowGap - 9.5));
            float followCap = std::sqrt(aheadSpd * aheadSpd + 2.0f * 18.0f * clearance);
            if (yellowGap < 11.5) {
                followCap = std::min(followCap, aheadSpd * glm::clamp(static_cast<float>(yellowGap - 5.0) / 6.5f, 0.0f, 0.96f));
            }
            cautionTarget = std::min(cautionTarget, followCap);
        }
        if (forwardSpeed > cautionTarget) {
            float decelRate = (ahead && yellowGap < 24.0) ? 32.0f : (neutralised() ? 18.0f : 22.0f);
            float limited = std::max(cautionTarget, prevForwardSpeed - decelRate * dt);
            if (ahead && yellowGap < 6.5) {
                limited = std::min(limited, std::max(0.0f, aheadSpd - 1.0f));
            }
            state.brakeTelemetry = std::max(state.brakeTelemetry, glm::clamp((forwardSpeed - limited) / (DRIVE_BRAKE * dt), 0.0f, 1.0f));
            forwardSpeed = limited;
        }
    }

    // Pit entry & pit lane speed control (Assisted automatic braking vs Manual pit limiter).
    if (forwardSpeed > 0.0f) {
        if (pitAssistMode == PitAssistMode::Assisted && (pitLane || approachingAssistedPit)) {
            float entrySpeed = PIT_SPEED_LIMIT - 1.5f; // ~74.6 km/h safe entry/transit speed
            float targetSpeed = pitLane
                ? entrySpeed
                : std::sqrt(entrySpeed * entrySpeed + 2.0f * 28.0f * std::max(0.0f, pitApproachDistance));
            if (pitLane && state.pitStopCooldown <= 0.0f) {
                glm::vec3 toBox = pitStations[state.pitStation] - currentPos;
                if (toBox.x >= -3.0f && std::abs(toBox.z) < 7.0f) {
                    targetSpeed = std::min(targetSpeed, std::sqrt(14.0f * std::max(0.0f, toBox.x)));
                }
            }
            if (forwardSpeed > targetSpeed) {
                float limitedSpeed = std::max(targetSpeed, prevForwardSpeed - 32.0f * dt);
                if (pitLane) limitedSpeed = std::min(limitedSpeed, PIT_SPEED_LIMIT - 0.25f);
                state.brakeTelemetry = std::max(state.brakeTelemetry, glm::clamp((forwardSpeed - limitedSpeed) / (DRIVE_BRAKE * dt), 0.0f, 1.0f));
                forwardSpeed = limitedSpeed;
            }
        } else if (pitAssistMode == PitAssistMode::Manual && state.rules.pitLimiter) {
            float targetSpeed = PIT_SPEED_LIMIT - 0.35f;
            if (forwardSpeed > targetSpeed) {
                float limitedSpeed = std::max(targetSpeed, prevForwardSpeed - 28.0f * dt);
                state.brakeTelemetry = std::max(state.brakeTelemetry, glm::clamp((forwardSpeed - limitedSpeed) / (DRIVE_BRAKE * dt), 0.0f, 1.0f));
                forwardSpeed = limitedSpeed;
            }
        }
    }
    state.velocity = oldForward * forwardSpeed + oldRight * lateralSpeed;

    float speedMag = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
    float maxSteer = 0.52f / (1.0f + 0.035f * speedMag);
    state.steerAngle += (steerInput * maxSteer - state.steerAngle) * (1.0f - std::exp(-9.0f * dt));

    float yawRate = (forwardSpeed / wheelbase) * std::tan(state.steerAngle);
    // Limit body rotation at speed while letting slicks on standing water wash wide.
    float steerGrip = frontGrip * (1.0f - 0.6f * frontLock);
    float maxYawRate = DRIVE_LATERAL_LIMIT * steerGrip * diffFx.turnInMult * cornerMassScale / std::max(1.0f, std::abs(forwardSpeed));
    yawRate = glm::clamp(yawRate, -maxYawRate, maxYawRate);
    if (handbrake && forwardSpeed > 2.0f) {
        yawRate *= 1.45f;
    }
    state.yaw += yawRate * dt;

    glm::vec3 forward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
    glm::vec3 right(std::sin(state.yaw), 0.0f, std::cos(state.yaw));
    forwardSpeed = glm::dot(state.velocity, forward);
    lateralSpeed = glm::dot(state.velocity, right);

    float lateralGrip = (steerGrip + rearGrip * (1.0f - 0.36f * driveSlip - 0.30f * rearLock)) * 0.5f;
    float lateralResponse = (handbrake ? 2.0f : 30.0f * suspFx.responseMult) * lateralGrip;
    float lateralLimit = (handbrake ? 11.0f : 56.0f) * lateralGrip * cornerMassScale * dt;
    float correction = lateralSpeed * (1.0f - std::exp(-lateralResponse * dt));
    lateralSpeed -= glm::clamp(correction, -lateralLimit, lateralLimit);
    if (std::abs(lateralSpeed) > 2.0f) {
        float scrub = 0.18f * std::abs(lateralSpeed) * dt;
        forwardSpeed = std::abs(forwardSpeed) <= scrub ? 0.0f : forwardSpeed - std::copysign(scrub, forwardSpeed);
    }

    state.velocity = forward * forwardSpeed + right * lateralSpeed;
    state.speed = forwardSpeed;

    float longAccel = (forwardSpeed - prevForwardSpeed) / dt;
    float rollTarget = glm::clamp(yawRate * forwardSpeed * 0.00065f * suspFx.rollMult, -0.065f, 0.065f);
    float pitchTarget = glm::clamp(longAccel * 0.0018f, -0.045f, 0.045f);
    state.roll += (rollTarget - state.roll) * (1.0f - std::exp(-6.0f * dt));

    glm::vec3 position(state.pose[3]);
    glm::vec3 target = position + state.velocity * dt;

    state.audioImpact = std::max(0.0f, state.audioImpact - dt * 4.5f);
    resolveCarCollisions(state, target, forward, dt);
    float afterCarSpeed = glm::dot(state.velocity, forward);
    if (std::abs(afterCarSpeed - forwardSpeed) > 3.5f) {
        state.audioImpact = std::max(state.audioImpact, glm::clamp(std::abs(afterCarSpeed - forwardSpeed) / 18.0f, 0.2f, 1.0f));
    }
    glm::vec3 wallNormal = resolveStaticCollisions(state, target, forward);
    if (glm::length(wallNormal) > 1e-5f) {
        glm::vec3 n = glm::normalize(wallNormal);
        float vn = glm::dot(state.velocity, n);
        if (vn < 0.0f) {
            if (-vn > 2.5f) {
                state.audioImpact = std::max(state.audioImpact, glm::clamp((-vn - 2.0f) / 16.0f, 0.2f, 1.0f));
            }
            float restitution = (-vn > 10.0f) ? 0.22f : 0.0f;
            state.velocity -= n * ((1.0f + restitution) * vn);
            float scrapeScale = std::max(0.85f, 1.0f - (-vn) * 0.01f) * std::exp(-1.5f * dt);
            state.velocity *= scrapeScale;
        }
    }

    state.speed = glm::dot(state.velocity, forward);
    float lateralSlip = std::abs(lateralSpeed) / 6.0f;
    state.audioSlip = glm::clamp(std::max({lateralSlip, frontLock, rearLock, driveSlip}), 0.0f, 1.0f);
    state.audioThrottle = appliedThrottle;
    updateTires(state, {groundSpeed(state), glm::length(target - position), longAccel / 20.0f,
                        yawRate * forwardSpeed / DRIVE_LATERAL_LIMIT, lateralSlip + frontLock,
                        lateralSlip + rearLock + driveSlip}, dt);
    float travelled = glm::dot(target - position, forward);
    spinWheels(state, travelled, frontLock, rearLock, driveSlip);

    if (hasElevation && !isInsidePitLane(target)) {
        glm::vec3 tangent;
        target.y = samplePath(nearestSplineDistance(target), tangent).y;
        pitchTarget += std::atan(glm::dot(forward, tangent) * tangent.y);
    }
    state.pitch += (pitchTarget - state.pitch) * (1.0f - std::exp(-8.0f * dt));
    state.pose = buildCarPose(target, state.yaw, state.roll, state.pitch);
    updateCarTransforms(state);
}

