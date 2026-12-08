#include "Game.hpp"

RaceControl control;
bool neutralised() {
    return phase == SessionPhase::Racing && control.flag != ControlFlag::Green;
}
bool pitEntryClosed() {
    return neutralised() && (control.flag == ControlFlag::Red ||
        (control.flag == ControlFlag::SafetyCar && control.elapsed < 10));
}
void setControlFlag(ControlFlag flag) {
    if (phase != SessionPhase::Racing || (std::isfinite(winnerTime) && flag!=ControlFlag::Green) || control.flag == flag) return;
    control.flag = flag;
    control.elapsed = control.clearTime = 0;
    if (flag == ControlFlag::VSC) control.vscDelta.fill(0);
    if (flag == ControlFlag::SafetyCar) {
        control.paceDistance = cars[raceOrder().front()].timing.splineT * lapLength + 85;
    }
    const char* messages[] = {"Green flag. Racing resumes.", "Virtual safety car. Reduce speed, no overtaking.",
        "Safety car deployed. Pit entry closed. Form a single file.", "Safety car in this lap. Hold position.",
        "Red flag. Race suspended. Prepare for a standing restart."};
    radioChannel.queue(RadioTopic::Report,messages[static_cast<int>(flag)],0);
    if (flag == ControlFlag::Red) {
        for (auto& car : cars) {
            car.speed = 0;
            car.velocity = {};
            car.audioThrottle = car.audioSlip = 0;
            syncCarRenderState(car);
        }
    }
}

glm::mat4 safetyCarPose() {
    glm::vec3 tangent;
    float offset = control.flag == ControlFlag::Returning
        ? 12.f * glm::smoothstep(lapLength-110,lapLength-15,wrapSplineDistance(control.paceDistance)) : 0;
    glm::vec3 p = lanePoint(control.paceDistance,offset,&tangent);
    return buildCarPose(p,std::atan2(-tangent.z,tangent.x),0,0);
}

void updateRaceControl(float dt) {
    if (phase != SessionPhase::Racing || !carsMoving || lapLength <= 0) return;
    if (std::isfinite(winnerTime)) {
        if (neutralised()) setControlFlag(ControlFlag::Green);
        return;
    }
    control.elapsed += dt;
    int hazards = 0;
    bool fieldCollected = true;
    float longest = 0;
    std::array<bool,CAR_COUNT> onTrack;
    for (int i=0;i<CAR_COUNT;++i) onTrack[i]=!cars[i].retired && !isPitting(cars[i]) && isOnRacingSurface(cars[i]);
    for (int i=0;i<CAR_COUNT;++i) {
        auto& car = cars[i];
        if (car.retired) {
            control.outside[i] = false;
            control.incidentTime[i] = 0;
            control.blue[i] = false;
            control.limits[i] = 0;
            continue;
        }
        bool eligible = !isPitting(car) && car.timing.continuousStep;
        glm::vec3 tangent;
        glm::vec3 center = samplePath(car.timing.splineT*lapLength,tangent);
        glm::vec3 right(-tangent.z,0,tangent.x);
        bool outside = eligible;
        int side = 0;
        for (const auto& wheel : coords.wheelCenters) {
            glm::vec3 hub = glm::vec3(car.pose*glm::vec4(wheel*car.scale,1));
            float lateral = glm::dot(hub-center,right);
            int wheelSide = lateral>0 ? 1 : -1;
            if (std::abs(lateral) <= trackHalfWidth+.15f*car.scale || (side && side!=wheelSide)) outside=false;
            side = wheelSide;
        }
        TrackLimitsMode effLimits = isPlayerControlledCar(car) ? trackLimitsMode : TrackLimitsMode::UltraRealistic;
        if (outside && !control.outside[i] && groundSpeed(car)>3 && effLimits != TrackLimitsMode::Off) {
            int penaltyEvery = (effLimits == TrackLimitsMode::Softened) ? 9 : 3;
            if (++control.infringements[i] % penaltyEvery == 0) addRacePenalty(car, RacePenalty::TrackLimits);
        }
        control.outside[i]=outside;
        bool hazard = eligible && raceTime-control.restartTime>6 && !(fastForwardToPit && i == focusedCar) &&
                      (outside || (hasPuncture(car) && groundSpeed(car)<9.f) || (groundSpeed(car)<2 && car.rules.slowTime>.6f));
        control.incidentTime[i] = hazard ? control.incidentTime[i]+dt : 0;
        if (control.incidentTime[i]>2) ++hazards;
        longest=std::max(longest,control.incidentTime[i]);
        bool previouslyBlue = control.blue[i];
        control.blue[i]=false;
        float nearest=lapLength;
        float aheadSpeed=18;
        for (int j=0;j<CAR_COUNT;++j) {
            if (i==j || cars[j].retired || isPitting(cars[j])) continue;
            const auto& ahead=cars[j];
            double gap=forwardLapGap(car.timing.splineT,ahead.timing.splineT)*lapLength;
            if (gap<nearest && groundSpeed(ahead)>2 && onTrack[j]) {
                nearest=gap;
                aheadSpeed=groundSpeed(ahead);
            }
            if (!neutralised() && eligible && onTrack[j] && ahead.timing.raceProgress()>car.timing.raceProgress()+.90 &&
                (lapLength-gap)<80 && groundSpeed(ahead)>groundSpeed(car)-1)
                control.blue[i]=true;
        }
        if (control.blue[i] && !previouslyBlue && i == focusedCar)
            radioChannel.queue(RadioTopic::BlueFlag,"Blue flags. Faster traffic behind. Leave room on the straight.",15);
        float limit=DRIVE_MAX_SPEED;
        if (control.flag==ControlFlag::VSC) {
            // Positive delta is time in hand against the 24 m/s reference.
            if (eligible && control.elapsed>3) {
                double travel=(car.timing.raceProgress()-car.prev.progress)*lapLength;
                control.vscDelta[i]=glm::clamp(control.vscDelta[i]+dt-float(std::max(0.,travel)/24),-5.f,2.f);
            }
            limit=24+std::min(0.f,control.vscDelta[i])*1.5f;
        }
        if (control.flag==ControlFlag::SafetyCar || control.flag==ControlFlag::Returning) {
            double gap=forwardLapGap(car.timing.splineT,wrapSplineDistance(control.paceDistance)/lapLength)*lapLength;
            if (onTrack[i] && gap>CAR_COUNT*18.f) fieldCollected=false;
            if (gap<nearest) {nearest=gap; aheadSpeed=18;}
            limit=glm::clamp(aheadSpeed+.65f*(nearest-12),0.f,37.f);
        }
        control.limits[i]=limit;
    }
    control.clearTime = hazards ? 0 : control.clearTime+dt;
    if (control.flag==ControlFlag::SafetyCar || control.flag==ControlFlag::Returning) {
        float before=wrapSplineDistance(control.paceDistance);
        control.paceDistance+=18*dt;
        if (control.flag==ControlFlag::Returning && wrapSplineDistance(control.paceDistance)<before)
            setControlFlag(ControlFlag::Green);
    }
    if ((hazards>=2 && longest>14) || longest>40) setControlFlag(ControlFlag::Red);
    else if ((control.flag==ControlFlag::Green || control.flag==ControlFlag::VSC) && (hazards>=2 || longest>7))
        setControlFlag(ControlFlag::SafetyCar);
    else if (control.flag==ControlFlag::Green && longest>2) setControlFlag(ControlFlag::VSC);
    else if (control.flag==ControlFlag::VSC && control.clearTime>5 && control.elapsed>8) setControlFlag(ControlFlag::Green);
    else if (control.flag==ControlFlag::SafetyCar && control.clearTime>12 && control.elapsed>30 &&
             (fieldCollected || control.elapsed>180))
        setControlFlag(ControlFlag::Returning);
}
