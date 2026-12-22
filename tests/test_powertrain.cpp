#include "CarPhysics.hpp"
#include "GameState.hpp"
#include "GameTypes.hpp"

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
    // 1. 8-speed gearbox spans speeds from standstill to Monza DRS top speed (350+ km/h).
    check(gearForSpeed(0.0f) == 1, "standstill selects 1st gear");
    check(gearForSpeed(20.0f) == 1, "low speed stays in 1st gear");
    check(gearForSpeed(55.0f) == 4, "mid-corner speed selects 4th gear");
    check(gearForSpeed(95.0f) == 8, "high straight speed selects 8th gear");

    // 2. RPM from wheel speed scales linearly with speed in gear and clamps at idle.
    checkNear(wheelRpmForSpeed(0.0f, 1), ENGINE_IDLE_RPM, 1e-3f, "standstill clamps at idle RPM");
    checkNear(wheelRpmForSpeed(GEAR_REDLINE_SPEED[3], 4), ENGINE_REDLINE_RPM, 1.0f, "gear 4 redline speed hits redline RPM");
    check(wheelRpmForSpeed(30.0f, 4) > wheelRpmForSpeed(30.0f, 6), "lower gear produces higher RPM at same speed");

    // 3. Engine torque curve peaks in power band and cuts at redline.
    check(engineTorqueFactor(10500.0f) > engineTorqueFactor(4500.0f), "power band torque exceeds low-RPM lugging");
    checkNear(engineTorqueFactor(ENGINE_REDLINE_RPM), 0.0f, 1e-5f, "rev limiter cuts drive torque at redline");
    check(gearWheelAccel(1, 10000.0f) > gearWheelAccel(6, 10000.0f), "1st gear multiplies torque more than 6th gear");

    // 4. Shift lights ramp across [7800 .. ENGINE_SHIFT_RPM] and trigger >= 1.0 at shift point.
    checkNear(shiftLightsFraction(5000.0f), 0.0f, 1e-5f, "shift lights off at low RPM");
    check(shiftLightsFraction(9650.0f) > 0.45f && shiftLightsFraction(9650.0f) < 0.55f, "shift lights ~50% mid-band");
    check(shiftLightsFraction(ENGINE_SHIFT_RPM) >= 1.0f, "shift lights full/flash at shift RPM");

    // 5. Manual shifting & downshift over-rev protection.
    CarState car;
    car.gear = 4;
    car.speed = 60.0f; // near 4th gear redline (~11437 RPM); 3rd gear would be ~13811 RPM -> blocked
    check(!requestDownshift(car) && car.gear == 4, "over-rev protection blocks unsafe downshift");
    car.speed = 42.0f; // safe for 3rd gear (~9668 RPM)
    check(requestDownshift(car) && car.gear == 3, "safe downshift succeeds");
    check(requestUpshift(car) && car.gear == 4 && car.shiftTimer > 0.0f, "upshift increments gear with shift cut");
    car.gear = 8;
    check(!requestUpshift(car) && car.gear == 8, "cannot upshift past 8th gear");
    car.gear = 1;
    car.speed = 0.0f;
    check(requestDownshift(car) && car.gear == 0, "1 -> Neutral at standstill");
    check(requestDownshift(car) && car.gear == -1, "Neutral -> Reverse at standstill");

    // 6. Fuel mass model slows heavy cars and burns fuel with throttle & RPM.
    checkNear(fuelMassFactor(0.0f), 1.0f, 1e-5f, "empty tank mass factor is 1.0");
    check(fuelMassFactor(MAX_FUEL_KG) < 0.90f, "full 110 kg fuel tank reduces acceleration/mass factor");
    check(fuelPaceFactor(MAX_FUEL_KG) < fuelPaceFactor(QUALI_FUEL_KG), "full race fuel is slower than qualifying fuel");
    check(startingFuelForSession(SessionPhase::Qualifying, 53) == QUALI_FUEL_KG, "qualifying uses low fuel");
    check(startingFuelForSession(SessionPhase::Racing, 53) > 100.0f, "full 53-lap Monza race loads >100 kg fuel");
    check(startingFuelForSession(SessionPhase::Racing, 5) < 20.0f, "5-lap sprint race loads light fuel");

    car.fuelKg = 10.0f;
    burnFuel(car, 1.0f, 11000.0f, 10.0f);
    float fullThrottleLeft = car.fuelKg;
    car.fuelKg = 10.0f;
    burnFuel(car, 0.0f, 4500.0f, 10.0f);
    float coastingLeft = car.fuelKg;
    check(fullThrottleLeft < coastingLeft && fullThrottleLeft < 10.0f, "full throttle burns more fuel than coasting");

    // 7. Engine/ERS modes (Save / Normal / Push) & Race Fuel Load.
    check(shiftEngineMode(EngineMode::Normal, -1) == EngineMode::Save, "shiftEngineMode down selects Save");
    check(shiftEngineMode(EngineMode::Save, -1) == EngineMode::Save, "shiftEngineMode clamps at Save");
    check(shiftEngineMode(EngineMode::Normal, 1) == EngineMode::Push, "shiftEngineMode up selects Push");
    check(shiftEngineMode(EngineMode::Push, 1) == EngineMode::Push, "shiftEngineMode clamps at Push");

    auto burnInMode = [](EngineMode mode) {
        CarState c;
        c.fuelKg = 20.0f;
        c.engineMode = mode;
        burnFuel(c, 1.0f, 11000.0f, 10.0f);
        return 20.0f - c.fuelKg;
    };
    float saveBurn = burnInMode(EngineMode::Save);
    float normBurn = burnInMode(EngineMode::Normal);
    float pushBurn = burnInMode(EngineMode::Push);
    check(saveBurn < normBurn && normBurn < pushBurn, "fuel burn scales Save < Normal < Push");

    auto regenInMode = [](EngineMode mode) {
        CarState c;
        c.rules.battery = 0.2f;
        c.engineMode = mode;
        recoverEnergy(c, 30.0f);
        return c.rules.battery - 0.2f;
    };
    check(regenInMode(EngineMode::Save) > regenInMode(EngineMode::Normal) &&
          regenInMode(EngineMode::Normal) > regenInMode(EngineMode::Push),
          "ERS regen scales Save > Normal > Push");

    lapLength = 5793.0f;
    float lightFuel = raceFuelLoadKg(10, FuelLoad::Light);
    float stdFuel = raceFuelLoadKg(10, FuelLoad::Standard);
    float heavyFuel = raceFuelLoadKg(10, FuelLoad::Heavy);
    check(lightFuel < stdFuel && stdFuel < heavyFuel, "raceFuelLoadKg orders Light < Standard < Heavy");
    check(lightFuel < 10.0f * nominalFuelPerLap(), "Light fuel load requires fuel management");

    // Exercise direction changes through the same inputs as player driving.
    phase = SessionPhase::Qualifying;
    carsMoving = true;
    CarState& driver = cars[0];
    driver.manual = true;
    driver.speed = 0.0f;
    fitTires(driver, 0, true);

    gearboxMode = GearboxMode::Automatic;
    pressedKeys[GLFW_KEY_S] = GL_TRUE;
    for (int step = 0; step < 120; ++step) updateManualCar(driver, FIXED_DT);
    check(driver.gear == -1 && driver.speed < -2.0f, "holding S engages automatic reverse");

    pressedKeys[GLFW_KEY_S] = GL_FALSE;
    pressedKeys[GLFW_KEY_W] = GL_TRUE;
    float reverseSpeed = driver.speed;
    updateManualCar(driver, FIXED_DT);
    check(driver.gear == -1 && driver.speed > reverseSpeed,
          "W brakes while the automatic car is still reversing");
    for (int step = 0; step < 120; ++step) updateManualCar(driver, FIXED_DT);
    check(driver.gear >= 1 && driver.speed > 2.0f, "holding W resumes forward driving without a reset");

    gearboxMode = GearboxMode::Manual;
    driver.gear = -1;
    driver.speed = 0.0f;
    driver.velocity = glm::vec3(0.0f);
    for (int step = 0; step < 60; ++step) updateManualCar(driver, FIXED_DT);
    check(driver.gear == -1 && driver.speed < -2.0f, "W still drives in manually selected reverse");
    pressedKeys[GLFW_KEY_W] = GL_FALSE;

    if (failures == 0) {
        std::printf("All powertrain and fuel unit tests passed.\n");
    }
    return failures == 0 ? 0 : 1;
}
