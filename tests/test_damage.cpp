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
    carsMoving = true;
    raceTime = 50;
    raceLaps = 5;
    winnerTime = NO_TIME;
    for (int i=0; i<CAR_COUNT; ++i) {
        cars[i].pose = buildCarPose({50.f*i,0,0},0,0,0);
        cars[i].timing.completedLaps = 0;
    }
    auto& car = cars[0];
    auto& other = cars[1];
    other.pose = buildCarPose({4,0,0},0,0,0);
    other.speed = 20;
    glm::vec3 pos(0), forward(1,0,0);
    car.velocity = {22,0,0};
    resolveCarCollisions(car,pos,forward,FIXED_DT);
    check(car.frontWingDamage == 0 && other.floorDamage == 0,"parking tap caused damage");
    pos = {};
    car.velocity.x = 53;
    resolveCarCollisions(car,pos,forward,FIXED_DT);
    check(car.frontWingDamage == 1 && other.frontWingDamage == 0, "front/rear impact attribution");
    check(car.floorDamage > 0 && other.floorDamage > 0,"missing damage to collision partner");

    car.frontWingDamage = car.floorDamage = 0;
    other.floorDamage = 0;
    car.speed = 52;
    other.speed = 13;
    resolveAiImpacts();
    check(car.frontWingDamage == 1 && other.floorDamage > 0 && car.speed < 52,
          "AI pair impact not resolved");

    // A small wall beside the right-front wheel. Straight-line tangential
    // motion must not turn a positional overlap into an impact.
    colliders.clear();
    Aabb post{};
    post.min = {1.15f,0,.8f};
    post.max = {1.45f,1,1.3f};
    colliders.push_back(post);
    car.frontWingDamage = car.floorDamage = 0;
    fitTires(car,1,true);
    car.speed = 45;
    car.velocity = {45,0,0};
    float initialGrip = tireGrip(car,0);
    pos = {};
    resolveStaticCollisions(car,pos,forward);
    check(car.floorDamage == 0,"parallel wall scrape caused impact damage");
    car.velocity = {0,0,32};
    pos = {};
    resolveStaticCollisions(car,pos,forward);
    check(car.tires[1].carcassDamage == 1 && car.tires[0].carcassDamage == 0 &&
          car.tires[2].carcassDamage == 0 && car.tires[3].carcassDamage == 0,"incorrect puncture location");
    check(tireGrip(car,0) < initialGrip && surfaceRollingResistance(car,30) > 2,
          "puncture did not change physics");
    car.timing.completedLaps = 1;
    check(decideAiStop(0).call == PitCall::Damage,"AI did not call a damage stop");

    car.frontWingDamage = 1;
    float floorBefore = car.floorDamage;
    startPitStop(0,false);
    check(car.pitServiceDuration > PIT_STOP_DURATION,"wing replacement missing service time");
    updateCarPitStop(car,PIT_STOP_DURATION);
    check(car.pitStopActive && car.frontWingDamage == 1,"wing repaired prematurely");
    updateCarPitStop(car,car.pitServiceDuration);
    check(!car.pitStopActive && !hasPuncture(car) && car.frontWingDamage == 0,"service failed");
    check(car.floorDamage == floorBefore,"tyre stop repaired structural floor damage");
    car.speed = 50;
    float damagedGrip = tireGrip(car,0);
    car.floorDamage = 0;
    check(tireGrip(car,0) > damagedGrip,"missing floor downforce loss");
    // A limping car on the racing surface can cause a caution. Once it
    // enters the pits it no longer counts as an obstruction.
    glm::vec3 tangent;
    auto trackPos = lanePoint(500,0,&tangent);
    car.pose = buildCarPose(trackPos,std::atan2(-tangent.z,tangent.x),0,0);
    car.timing.splineT = 500/lapLength;
    car.timing.continuousStep = true;
    car.pitRoute = PitRoute::Racing;
    car.tires[1].carcassDamage = 1;
    car.speed = 7;
    for (int i=1;i<CAR_COUNT;++i) cars[i].pitRoute = PitRoute::Leaving;
    for (int tick=0;tick<900;++tick) updateRaceControl(FIXED_DT);
    check(control.flag == ControlFlag::SafetyCar,"persistent slow puncture failed to deploy safety car");
    car.pitRoute = PitRoute::Entering;
    updateRaceControl(FIXED_DT);
    check(control.incidentTime[0] == 0,"pit entry did not clear obstruction");

    // Verify player-only damage setting: DamageMode::Off protects player (car 0) while AI (car 1) keeps Ultra-Realistic damage.
    selectedDriver = 0;
    damageMode = DamageMode::Off;
    car.frontWingDamage = car.floorDamage = 0.0f;
    other.frontWingDamage = other.floorDamage = 0.0f;
    fitTires(car, 1, true);
    fitTires(other, 1, true);
    car.pose = buildCarPose({0, 0, 0}, 0, 0, 0);
    other.pose = buildCarPose({4, 0, 0}, 0, 0, 0);
    other.speed = 20.0f;
    other.yaw = 0.0f;
    car.velocity = {53.0f, 0, 0};
    pos = {};
    resolveCarCollisions(car, pos, forward, FIXED_DT);
    check(car.frontWingDamage == 0.0f && car.floorDamage == 0.0f && !hasPuncture(car),
          "DamageMode::Off must protect player's car");
    check(other.floorDamage > 0.0f,
          "AI car must still take Ultra-Realistic damage when player damage is Off");
    damageMode = DamageMode::UltraRealistic;

    // A light bump against a stationary AI car must not launch it forward.
    car.pose = buildCarPose({0, 0, 0}, 0, 0, 0);
    other.pose = buildCarPose({4, 0, 0}, 0, 0, 0);
    other.speed = 0.0f;
    other.yaw = 0.0f;
    car.velocity = {1.5f, 0, 0};
    pos = {};
    resolveCarCollisions(car, pos, forward, FIXED_DT);
    check(other.speed == 0.0f, "light bump must not launch a stationary AI car");
    // Straight rear-end contacts must separate both poses and spline positions.
    for (float closing : {3.f, 4.f, 0.f, -2.f}) {
        car = CarState{};
        other = CarState{};
        car.pose = buildCarPose({0,0,0},0,0,0);
        other.pose = buildCarPose({4,0,0},0,0,0);
        car.distance = 100.f;
        other.distance = 104.f;
        car.speed = 10.f + closing;
        other.speed = 10.f;
        resolveAiImpacts();
        check(other.pose[3].x - car.pose[3].x >= 4.499f &&
              other.distance - car.distance >= 4.499f, "AI overlap persisted");
        const float impulse = 0.5f * std::max(0.f, closing);
        check(std::abs(car.speed - (10.f + closing - impulse)) < .001f &&
              std::abs(other.speed - (10.f + impulse)) < .001f, "incorrect AI contact speed");
        check(car.frontWingDamage == 0 && car.floorDamage == 0 && other.floorDamage == 0,
              "slow AI contact caused damage");
    }
    return 0;
}
