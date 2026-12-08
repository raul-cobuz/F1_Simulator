#include "Game.hpp"

#include <cstdlib>
#include <iostream>

static void check(bool passed, const char* message) {
    if (!passed) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static void place(int index, float distance, float offset, int laps) {
    auto& car = cars[index];
    glm::vec3 direction;
    auto position = lanePoint(distance,offset,&direction);
    car.pose = buildCarPose(position,std::atan2(-direction.z,direction.x),0,0);
    car.distance = distance;
    car.timing.splineT = distance/lapLength;
    car.timing.completedLaps = laps;
    car.timing.continuousStep = true;
    car.speed = 25;
    car.prev.progress = car.timing.raceProgress();
}

int main() {
    loadSceneCoords();
    buildPath();
    initCars();
    phase = SessionPhase::Racing;
    raceTime = 20;
    winnerTime = NO_TIME;
    for (int i=0;i<CAR_COUNT;++i) place(i,240+10*i,0,1);
    place(0,320,0,1);
    place(1,270,0,2);
    updateRaceControl(FIXED_DT);
    check(control.blue[0],"missing blue flag for backmarker");
    for (int n=0;n<3;++n) {
        place(0,320,12,1);
        for (int t=0;t<5;++t) updateRaceControl(FIXED_DT);
        place(0,320,0,1);
        updateRaceControl(FIXED_DT);
    }
    check(control.infringements[0]==3 && cars[0].rules.penaltyPending==5,"excursion counted per tick");
    place(0,320,12,1);
    for (int t=0;t<360;++t) updateRaceControl(FIXED_DT);
    check(control.flag==ControlFlag::VSC && !drsAllowed(cars[0]),"VSC deployment");
    for (int t=0;t<600;++t) updateRaceControl(FIXED_DT);
    check(control.flag==ControlFlag::SafetyCar && pitEntryClosed(),"SC escalation and pit closure");
    for (int t=0;t<1201;++t) updateRaceControl(FIXED_DT);
    check(!pitEntryClosed() && control.limits[1]>0,"pit reopening and pace target");
    place(0,320,0,1);
    for (int t=0;t<3600;++t) {
        for (int i=0;i<CAR_COUNT;++i) {
            float distance=wrapSplineDistance(control.paceDistance-12*(i+1));
            place(i,distance,0,i==1 ? 2 : 1);
        }
        updateRaceControl(FIXED_DT);
    }
    check(control.flag==ControlFlag::Returning,"safety car recall");
    control.paceDistance=lapLength-.05;
    updateRaceControl(FIXED_DT);
    check(!neutralised(),"safety car failed to release field");

    place(0,320,12,1);
    place(1,270,12,2);
    for (int t=0;t<1750 && control.flag!=ControlFlag::Red;++t) updateRaceControl(FIXED_DT);
    check(control.flag==ControlFlag::Red,"multiple persistent incidents should suspend race");
    auto strikesBeforeSuspension=control.infringements;
    double stoppedAt=raceTime;
    for (int t=0;t<970 && phase==SessionPhase::Racing;++t) sessionTick();
    check(phase==SessionPhase::Grid && raceTime==stoppedAt,"clock advanced during suspension");
    check(cars[0].rules.penaltyPending==5 && control.infringements==strikesBeforeSuspension,"restart lost penalty history");
    check(cars[1].distance==CAR_SETUPS[0].gridOffset,"restart grid order");

    // Verify TrackLimitsMode::Off and TrackLimitsMode::Softened (9 excursions -> +5s).
    phase = SessionPhase::Racing;
    control = {};
    cars[0].rules.penaltyPending = 0.0f;
    trackLimitsMode = TrackLimitsMode::Off;
    cars[1].rules.penaltyPending = 0.0f;
    for (int n = 0; n < 5; ++n) {
        place(0, 320, 12, 1);
        place(1, 270, 12, 1);
        updateRaceControl(FIXED_DT);
        place(0, 320, 0, 1);
        place(1, 270, 0, 1);
        updateRaceControl(FIXED_DT);
    }
    check(control.infringements[0] == 0 && cars[0].rules.penaltyPending == 0.0f,
          "TrackLimitsMode::Off must not count excursions or penalise player car");
    check(control.infringements[1] == 5 && cars[1].rules.penaltyPending == 5.0f,
          "AI cars must still enforce Ultra-Realistic track limits when player sets Off");

    trackLimitsMode = TrackLimitsMode::Softened;
    for (int n = 0; n < 8; ++n) {
        place(0, 320, 12, 1);
        updateRaceControl(FIXED_DT);
        place(0, 320, 0, 1);
        updateRaceControl(FIXED_DT);
    }
    check(control.infringements[0] == 8 && cars[0].rules.penaltyPending == 0.0f,
          "TrackLimitsMode::Softened should not penalise before 9 excursions");
    place(0, 320, 12, 1);
    updateRaceControl(FIXED_DT);
    check(control.infringements[0] == 9 && cars[0].rules.penaltyPending == 5.0f,
          "TrackLimitsMode::Softened should penalise at 9 excursions");
    trackLimitsMode = TrackLimitsMode::UltraRealistic;
    return 0;
}
