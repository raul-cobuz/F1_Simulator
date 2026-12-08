#include "CarPhysics.hpp"
#include "GameTypes.hpp"
#include "Race.hpp"
#include "Track.hpp"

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
    // surfaceGrip interpolates between the compound's dry and wet grip values.
    const TireCompoundInfo& soft = TIRE_COMPOUNDS[0];
    checkNear(surfaceGrip(soft, 0.0f), 1.10f, 1e-5f, "soft dry grip");
    checkNear(surfaceGrip(soft, 0.10f), 0.98f, 1e-5f, "soft grip at 10% water");
    checkNear(surfaceGrip(soft, 1.0f), 0.13f, 1e-5f, "soft full-wet grip");
    check(surfaceGrip(soft, 0.5f) < surfaceGrip(soft, 0.2f), "grip falls as water rises");

    // temperatureGrip peaks inside the tyre's optimal window and falls off outside it.
    TireState tyre;
    const TireThermalProfile& thermal = soft.thermal;
    tyre.surfaceTemp = tyre.coreTemp = (thermal.optimalMin + thermal.optimalMax) * 0.5f;
    checkNear(temperatureGrip(tyre, thermal), 1.0f, 1e-5f, "optimal tyre temperature grip");
    tyre.surfaceTemp = tyre.coreTemp = 0.0f;
    checkNear(temperatureGrip(tyre, thermal), 0.57f, 1e-4f, "cold tyre grip penalty");
    tyre.surfaceTemp = tyre.coreTemp = 200.0f;
    checkNear(temperatureGrip(tyre, thermal), 0.62f, 1e-4f, "overheated tyre grip penalty");

    // averageTireWear is the mean of the four tyre wear values.
    CarState car;
    car.tires[0].wear = 0.0f;
    car.tires[1].wear = 0.25f;
    car.tires[2].wear = 0.50f;
    car.tires[3].wear = 1.0f;
    checkNear(averageTireWear(car), 0.4375f, 1e-6f, "average tyre wear");

    // Catmull-Rom passes through its control points and is linear for collinear points.
    const glm::vec3 p0(0.0f), p1(1.0f, 0.0f, 0.0f), p2(2.0f, 0.0f, 0.0f), p3(3.0f, 0.0f, 0.0f);
    checkNear(catmullRom(p0, p1, p2, p3, 0.0f).x, 1.0f, 1e-5f, "spline start point");
    checkNear(catmullRom(p0, p1, p2, p3, 1.0f).x, 2.0f, 1e-5f, "spline end point");
    checkNear(catmullRom(p0, p1, p2, p3, 0.5f).x, 1.5f, 1e-5f, "spline midpoint");
    checkNear(catmullRomTangent(p0, p1, p2, p3, 0.0f).x, 1.0f, 1e-5f, "spline tangent");

    // wrapAngle keeps headings in [-pi, pi].
    const float pi = 3.14159265f;
    checkNear(wrapAngle(3.0f * pi), pi, 1e-5f, "wrap positive angles");
    checkNear(wrapAngle(-3.0f * pi), -pi, 1e-5f, "wrap negative angles");
    checkNear(wrapAngle(0.5f), 0.5f, 1e-6f, "leave small angles alone");

    // forwardLapGap returns the forward distance on a looping lap.
    checkNear(static_cast<float>(forwardLapGap(0.90, 0.10)), 0.20f, 1e-5f, "lap gap across the line");
    checkNear(static_cast<float>(forwardLapGap(0.10, 0.90)), 0.80f, 1e-5f, "lap gap within a lap");
    checkNear(static_cast<float>(forwardLapGap(0.25, 0.25)), 0.0f, 1e-6f, "zero lap gap");

    // A split must compare to the reference that existed before this crossing.
    CarTiming split;
    startTimedLap(split, 0);
    split.sectors[0].best = 21.0;
    recordTimingSegment(split, 0, SECTOR_END_T[0], 0, 20);
    check(split.sectors[0].crossedAt == 20.0 && split.sectors[0].deltaToPreviousBest == -1.0,
          "sector delta captured before updating personal best");
    recordTimingSegment(split, SECTOR_END_T[0], SECTOR_END_T[1], 20, 42);
    check(!std::isfinite(split.sectors[1].deltaToPreviousBest), "first split has no delta");

    // sectorAt maps progress onto the three timing sectors.
    check(sectorAt(0.0) == 0, "sector before first split");
    check(sectorAt(0.5) == 1, "sector between first and second split");
    check(sectorAt(0.9) == 2, "sector after second split");
    check(sectorAt(1.0) == 3, "sector at the finish line");

    // Drag reduction from DRS.
    checkNear(aerodynamicDrag(50.0f, true) / aerodynamicDrag(50.0f, false), 0.80f, 1e-5f, "DRS drag ratio");

    // isPitting covers both an active stop and entering/leaving the pit lane.
    CarState pitCar;
    check(!isPitting(pitCar), "car on track is not pitting");
    pitCar.pitRoute = PitRoute::Entering;
    check(isPitting(pitCar), "car entering the pits is pitting");
    pitCar.pitRoute = PitRoute::Racing;
    pitCar.pitStopActive = true;
    check(isPitting(pitCar), "car in a pit stop is pitting");

    if (failures == 0) {
        std::printf("All core unit tests passed.\n");
    }
    return failures == 0 ? 0 : 1;
}
