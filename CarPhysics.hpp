#pragma once

#include "GameTypes.hpp"

float surfaceGrip(const TireCompoundInfo& tire, float wetness);
float groundSpeed(const CarState& car);
bool isPlayerControlledCar(const CarState& car);
bool hasPuncture(const CarState& car);
bool needsDamageService(const CarState& car);
float aerodynamicDrag(float speed, bool drsActive);
float deploymentFraction(CarState& car, bool requested, float dt);
void recoverEnergy(CarState& car, float speedLost);
EngineMode shiftEngineMode(EngineMode mode, int step);
void updateCarTransforms(CarState& state, const glm::mat4& pose, float steerAngle, const std::array<float, 4>& wheelSpin);
void updateCarTransforms(CarState& state);
CarSnapshot captureCarSnapshot(const CarState& state);
void syncCarRenderState(CarState& state);
void snapshotCars();
glm::mat4 buildCarPose(const glm::vec3& pos, float yaw, float roll, float pitch);
void interpolateCarRenderState(CarState& state, float alpha);
void startTimedLap(CarTiming& timing, double time);
void rebaseCarTiming(CarState& car, float distance);
void sampleTireContacts(CarState& car);
float surfaceGripMultiplier(TrackSurface surface, float wetness);
float temperatureGrip(const TireState& tire, const TireThermalProfile& profile);
float wheelGrip(const TireState& tire, const TireCompoundInfo& compound, float wetness);
std::array<float, 2> axleGrip(const CarState& car, float wetness);
float tireGrip(const CarState& car, float wetness);
float averageTireWear(const CarState& car);
float surfaceRollingResistance(const CarState& car, float speed);
void fitTires(CarState& car, int compoundIndex, bool preheated = false);
void updateTires(CarState& car, const TireWork& work, float dt);
void spinWheels(CarState& car, float travelled, float frontLock = 0.0f, float rearLock = 0.0f, float powerSlip = 0.0f);
bool isPitting(const CarState& car);
bool isOnRacingSurface(const CarState& car);
glm::vec3 resolveStaticCollisions(CarState& state, glm::vec3& position, const glm::vec3& forward);
void resolveAiImpacts();
void resolveCarCollisions(CarState& state, glm::vec3& position, const glm::vec3& forward, float dt);
float remainingLongitudinalGrip(float lateralAcceleration, float grip);
int gearForSpeed(float speed);
float wheelRpmForSpeed(float speed, int gear);
float engineTorqueFactor(float rpm);
float gearWheelAccel(int gear, float rpm);
float fuelMassFactor(float fuelKg);
float fuelPaceFactor(float fuelKg);
float shiftLightsFraction(float rpm);
float startingFuelForSession(SessionPhase sessionPhase, int laps);
float nominalFuelPerLap();
float raceFuelLoadKg(int laps, FuelLoad load);
float carFuelPerLap(const CarState& car);
bool requestUpshift(CarState& car);
bool requestDownshift(CarState& car);
void burnFuel(CarState& car, float throttle, float rpm, float dt);
struct BrakeSetupEffects {
    float capacityMult = 1.0f;
    float frontLockScale = 1.0f;
    float rearLockScale = 1.0f;
};

struct TyrePressureEffects {
    float gripMult = 1.0f;
    float heatRateMult = 1.0f;
    float wearMult = 1.0f;
    float rollingDragDelta = 0.0f;
};

struct SuspensionEffects {
    float responseMult = 1.0f;
    float kerbGripBonus = 0.0f;
    float rollMult = 1.0f;
    float kerbBumpMult = 1.0f;
};

struct DifferentialEffects {
    float tractionMult = 1.0f;
    float exitSlipMult = 1.0f;
    float turnInMult = 1.0f;
};

GarageSetup clampGarageSetup(const GarageSetup& setup);
GarageSetup presetGarageSetup(SetupPreset preset);
float setupDragMultiplier(const GarageSetup& setup);
std::array<float, 2> setupAeroGripMultipliers(const GarageSetup& setup, float aeroLoad);
BrakeSetupEffects setupBrakeEffects(const GarageSetup& setup);
TyrePressureEffects setupTyrePressureEffects(float psi, bool front);
SuspensionEffects setupSuspensionEffects(const GarageSetup& setup);
DifferentialEffects setupDifferentialEffects(const GarageSetup& setup);
float estimatedTopSpeedKmh(const GarageSetup& setup, bool drsActive);

void updateManualCar(CarState& state, float dt);
