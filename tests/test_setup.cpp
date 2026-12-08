#include "CarPhysics.hpp"
#include "GameState.hpp"
#include "GameTypes.hpp"
#include "Race.hpp"
#include "Session.hpp"

#include <cmath>
#include <cstdio>

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

void checkNear(float actual, float expected, float tolerance, const char* what) {
    if (std::fabs(actual - expected) > tolerance) {
        std::printf("FAIL: %s (expected %.4f, got %.4f)\n", what, expected, actual);
        ++failures;
    }
}

} // namespace

int main() {
    // 1. Default Balanced setup produces exact 1.0x neutral modifiers (zero regression).
    GarageSetup balanced = presetGarageSetup(SetupPreset::Balanced);
    checkNear(setupDragMultiplier(balanced), 1.0f, 1e-5f, "balanced drag multiplier is 1.0");
    auto balAero = setupAeroGripMultipliers(balanced, 1.0f);
    checkNear(balAero[0], 1.0f, 1e-5f, "balanced front aero grip is 1.0");
    checkNear(balAero[1], 1.0f, 1e-5f, "balanced rear aero grip is 1.0");
    auto balBrake = setupBrakeEffects(balanced);
    checkNear(balBrake.capacityMult, 1.0f, 1e-5f, "balanced brake capacity is 1.0");
    checkNear(balBrake.frontLockScale, 1.0f, 1e-5f, "balanced front lock scale is 1.0");
    checkNear(balBrake.rearLockScale, 1.0f, 1e-5f, "balanced rear lock scale is 1.0");
    auto balFrontPsi = setupTyrePressureEffects(balanced.frontTyrePsi, true);
    checkNear(balFrontPsi.gripMult, 1.0f, 1e-5f, "balanced front PSI grip is 1.0");
    checkNear(balFrontPsi.rollingDragDelta, 0.0f, 1e-5f, "balanced front PSI rolling drag delta is 0.0");
    auto balSusp = setupSuspensionEffects(balanced);
    checkNear(balSusp.responseMult, 1.0f, 1e-5f, "balanced suspension response is 1.0");
    checkNear(balSusp.kerbGripBonus, 0.0f, 1e-5f, "balanced kerb grip bonus is 0.0");
    auto balDiff = setupDifferentialEffects(balanced);
    checkNear(balDiff.tractionMult, 1.0f, 1e-5f, "balanced diff traction is 1.0");
    checkNear(balDiff.exitSlipMult, 1.0f, 1e-5f, "balanced diff exit slip is 1.0");

    // 2. Wings trade aerodynamic drag & top speed against high-speed downforce grip.
    GarageSetup lowDrag = presetGarageSetup(SetupPreset::MonzaLowDrag);
    GarageSetup highDf = presetGarageSetup(SetupPreset::HighDownforce);
    check(setupDragMultiplier(lowDrag) < setupDragMultiplier(balanced), "Monza low drag has less drag than balanced");
    check(setupDragMultiplier(highDf) > setupDragMultiplier(balanced), "high downforce has more drag than balanced");
    check(estimatedTopSpeedKmh(lowDrag, false) > estimatedTopSpeedKmh(highDf, false), "low drag achieves higher top speed");
    check(estimatedTopSpeedKmh(lowDrag, true) > estimatedTopSpeedKmh(lowDrag, false), "DRS increases estimated top speed");

    CarState lowDfCar{}, highDfCar{};
    fitTires(lowDfCar, 0, true);
    fitTires(highDfCar, 0, true);
    lowDfCar.speed = 48.0f;
    highDfCar.speed = 48.0f;
    lowDfCar.setup = lowDrag;
    highDfCar.setup = highDf;
    auto lowGrip = axleGrip(lowDfCar, 0.0f);
    auto highGrip = axleGrip(highDfCar, 0.0f);
    check(highGrip[0] > lowGrip[0] && highGrip[1] > lowGrip[1], "high wing setup increases high-speed axle grip");

    // 3. Brake bias shifts front vs rear lock-up tendency.
    GarageSetup fwdBias = balanced;
    fwdBias.brakeBias = 63.0f;
    GarageSetup rearBias = balanced;
    rearBias.brakeBias = 51.0f;
    auto fwdFx = setupBrakeEffects(fwdBias);
    auto rearFx = setupBrakeEffects(rearBias);
    check(fwdFx.frontLockScale > rearFx.frontLockScale, "forward brake bias increases front lock tendency");
    check(rearFx.rearLockScale > fwdFx.rearLockScale, "rearward brake bias increases rear lock tendency");

    // 4. Tyre pressures trade mechanical grip & heat against rolling drag & wear.
    auto lowPsi = setupTyrePressureEffects(21.2f, true);
    auto highPsi = setupTyrePressureEffects(24.8f, true);
    check(lowPsi.gripMult > highPsi.gripMult, "lower PSI gives more mechanical grip");
    check(lowPsi.heatRateMult > highPsi.heatRateMult, "lower PSI generates more carcass heat");
    check(lowPsi.rollingDragDelta > highPsi.rollingDragDelta, "higher PSI reduces rolling resistance");

    // 5. Suspension stiffness trades turn-in & roll control against kerb grip & bump harshness.
    GarageSetup softSusp = balanced;
    softSusp.suspensionStiffness = 2.0f;
    GarageSetup stiffSusp = balanced;
    stiffSusp.suspensionStiffness = 9.0f;
    auto softFx = setupSuspensionEffects(softSusp);
    auto stiffFx = setupSuspensionEffects(stiffSusp);
    check(stiffFx.responseMult > softFx.responseMult, "stiffer suspension sharpens lateral response");
    check(stiffFx.rollMult < softFx.rollMult, "stiffer suspension reduces body roll");
    check(softFx.kerbGripBonus > stiffFx.kerbGripBonus, "softer suspension improves kerb grip");
    check(softFx.kerbBumpMult < stiffFx.kerbBumpMult, "softer suspension absorbs kerb bumps");

    // 6. Differential lock trades straight-line traction against exit slip & turn-in rotation.
    GarageSetup openDiff = balanced;
    openDiff.differentialLock = 50.0f;
    GarageSetup lockedDiff = balanced;
    lockedDiff.differentialLock = 95.0f;
    auto openFx = setupDifferentialEffects(openDiff);
    auto lockedFx = setupDifferentialEffects(lockedDiff);
    check(lockedFx.tractionMult > openFx.tractionMult, "higher diff lock increases on-throttle traction");
    check(lockedFx.exitSlipMult > openFx.exitSlipMult, "higher diff lock increases corner-exit slip");
    check(openFx.turnInMult > lockedFx.turnInMult, "more open diff improves turn-in rotation");

    // 7. Clamping enforces valid F1 ranges.
    GarageSetup extreme{-10.0f, 120.0f, 99.0f, 10.0f, 40.0f, -5.0f, 200.0f};
    GarageSetup clamped = clampGarageSetup(extreme);
    checkNear(clamped.frontWing, 1.0f, 1e-5f, "frontWing clamped to min");
    checkNear(clamped.rearWing, 50.0f, 1e-5f, "rearWing clamped to max");
    checkNear(clamped.brakeBias, 66.0f, 1e-5f, "brakeBias clamped to max");
    checkNear(clamped.frontTyrePsi, 21.0f, 1e-5f, "frontTyrePsi clamped to min");
    checkNear(clamped.rearTyrePsi, 23.5f, 1e-5f, "rearTyrePsi clamped to max");
    checkNear(clamped.suspensionStiffness, 1.0f, 1e-5f, "suspensionStiffness clamped to min");
    checkNear(clamped.differentialLock, 100.0f, 1e-5f, "differentialLock clamped to max");

    // 8. Retirement / DNF logic for both player and AI in Race & Qualifying.
    cars = {};
    finishTimes.fill(NO_TIME);
    selectedDriver = 0;
    phase = SessionPhase::Racing;
    for (int i = 0; i < CAR_COUNT; ++i) {
        cars[i].timing.completedLaps = 5;
        cars[i].timing.splineT = 0.5 - 0.01 * i;
        cars[i].speed = 40.0f;
    }
    // Retire an AI leader (car 1) and check it drops to the bottom of raceOrder & finalClassification.
    retireCar(1, "Terminal Damage");
    check(cars[1].retired && cars[1].speed == 0.0f, "retired AI car stops and is marked DNF");
    auto liveOrd = raceOrder();
    check(liveOrd.back() == 1, "retired AI car sorts to the back of live raceOrder");
    auto finalOrd = finalClassification();
    check(finalOrd.back() == 1, "retired AI car sorts to the back of finalClassification");

    // Retire the player from a Race -> transitions to Finished classification with DNF.
    cars[0].timing.completedLaps = 6; // ahead of car 1 before retiring
    retireCar(0, "Crash");
    check(cars[0].retired && phase == SessionPhase::Finished, "retiring player from race transitions to Finished");
    auto afterPlayerRetire = finalClassification();
    // Both car 0 (6 laps) and car 1 (5 laps) are retired, so they occupy the bottom 2 spots with car 0 ahead of car 1.
    check(afterPlayerRetire[CAR_COUNT - 2] == 0 && afterPlayerRetire[CAR_COUNT - 1] == 1,
          "retired cars rank below active cars, ordered by laps completed");

    // Retire the player from One-Shot Qualifying -> transitions to QualiResults with NO_TIME (DNF).
    cars = {};
    phase = SessionPhase::Qualifying;
    qualiRound = 0;
    qualiActive.fill(true);
    qualiCurrentTime.fill(NO_TIME);
    for (int i = 1; i < CAR_COUNT; ++i) qualiCurrentTime[i] = 82.0 + 0.2 * i;
    retireCar(0, "Retired");
    check(phase == SessionPhase::QualiResults, "retiring from qualifying transitions to QualiResults");
    check(!std::isfinite(qualiRoundTimes[0][0]), "retired player has non-finite (DNF) qualifying time");
    check(raceGridOrder[CAR_COUNT - 1] == 0, "retired player starts at the back of the grid (P20)");

    if (failures == 0) {
        std::printf("All setup physics tests passed.\n");
        return 0;
    }
    std::printf("%d setup test(s) failed.\n", failures);
    return 1;
}
