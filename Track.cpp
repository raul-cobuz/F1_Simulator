#include "Game.hpp"

#include "json.hpp"
using json = nlohmann::json;

void loadSceneCoords() {
    coords = SceneCoords{};
    colliders.clear();
    cornerCrowds.clear();
    std::ifstream file(circuitCatalog().at(selectedCircuit).directory + "/scene_coords.json");
    if (!file) {
        std::cout << "scene_coords.json not found, using built-in coordinates" << std::endl;
        return;
    }

    try {
        json j;
        file >> j;

        auto get_vec3 = [](const json& arr) -> glm::vec3 {
            return glm::vec3(arr.at(0).get<float>(), arr.at(1).get<float>(), arr.at(2).get<float>());
        };

        if (j.contains("pit_stations_gl") && j["pit_stations_gl"].size() == TEAM_COUNT)
            for (int i = 0; i < TEAM_COUNT; ++i) pitStations[i] = get_vec3(j["pit_stations_gl"][i]);
        if (j.contains("car_start_gl")) coords.carStart = get_vec3(j["car_start_gl"]);
        if (j.contains("track")) {
            trackHalfWidth = j["track"].value("width", 14.0f) * 0.5f;
            coords.tvTunnel = j["track"].value("tv_tunnel", std::array<float, 2>{});
        }
        if (j.contains("car_forward_gl")) coords.carForward = get_vec3(j["car_forward_gl"]);
        if (j.contains("wheel_axle_gl")) coords.wheelAxle = get_vec3(j["wheel_axle_gl"]);

        const char* wheelNames[4] = {"wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr"};
        if (j.contains("wheel_centers_gl")) {
            for (int i = 0; i < 4; ++i) {
                coords.wheelCenters[i] = get_vec3(j["wheel_centers_gl"].at(wheelNames[i]));
            }
        }

        if (j.contains("light_heads_gl")) {
            int index = 0;
            for (const auto& head : j["light_heads_gl"]) {
                if (index >= MAX_POINT_LIGHTS) break;
                coords.lightHeads[index++] = get_vec3(head);
            }
        }

        if (j.contains("waypoints_gl")) {
            for (const auto& wp : j["waypoints_gl"]) {
                coords.waypoints.push_back(get_vec3(wp));
            }
        }

        if (j.contains("aabb")) {
            auto parse_aabb = [&](const json& box) -> Aabb {
                Aabb b;
                b.min = get_vec3(box.at("min"));
                b.max = get_vec3(box.at("max"));
                return b;
            };

            if (j.contains("venue_boxes")) {
                for (const auto& box : j["venue_boxes"]) {
                    colliders.push_back(parse_aabb(box));
                    glm::vec3 facing = get_vec3(box.at("facing"));
                    glm::mat4 stand = glm::translate(glm::mat4(1), get_vec3(box.at("front_row")));
                    stand = glm::rotate(stand,std::atan2(facing.x,facing.z),glm::vec3(0,1,0));
                    stand = glm::scale(stand,glm::vec3(box.at("width").get<float>()/160, .7f/.9f, 1.7f/3));
                    cornerCrowds.push_back(glm::translate(stand,glm::vec3(0,0,-24)));
                }
            }
            if (j["aabb"].contains("barrier_segments")) {
                for (const auto& seg : j["aabb"]["barrier_segments"]) {
                    colliders.push_back(parse_aabb(seg));
                }
            }
            if (j["aabb"].contains("billboard_segments")) {
                for (const auto& seg : j["aabb"]["billboard_segments"]) {
                    colliders.push_back(parse_aabb(seg));
                }
            }
            if (j["aabb"].contains("start_bridge_pillars")) {
                for (const auto& seg : j["aabb"]["start_bridge_pillars"]) {
                    colliders.push_back(parse_aabb(seg));
                }
            }

            // Exclude pine_forest: its single AABB wraps the entire circuit around both sides of the track
            const char* colliderNames[6] = {"pit_building", "grandstand", "start_bridge", "crowd", "containers", "tower"};
            for (const char* name : colliderNames) {
                if (j["aabb"].contains(name)) {
                    colliders.push_back(parse_aabb(j["aabb"][name]));
                }
            }
        }
        if (j.contains("track") && j["track"].contains("drs_zone_gl")) {
            const auto& zone = j["track"]["drs_zone_gl"];
            glm::vec3 detection = get_vec3(zone.at("detection"));
            glm::vec3 start = get_vec3(zone.at("start"));
            glm::vec3 end = get_vec3(zone.at("end"));
            coords.drsDetection = detection;
            coords.drsStart = start;
            coords.drsEnd = end;
        }
    } catch (const json::exception& e) {
        std::cerr << "JSON parse error: " << e.what() << std::endl;
        return;
    }
}

glm::vec3 catmullRom(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t
                 + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

glm::vec3 catmullRomTangent(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t) {
    float t2 = t * t;
    return 0.5f * ((-p0 + p2)
                 + 2.0f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t
                 + 3.0f * (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t2);
}

bool hasElevation = false;

void buildPath() {
    hasElevation = false;
    splinePoints.clear();
    splineTangents.clear();
    splineArc.clear();
    lapLength = 0.0f;

    size_t count = coords.waypoints.size();
    if (count < 2) return;

    const int samplesPerSegment = 8;
    for (size_t i = 0; i < count; ++i) {
        glm::vec3 p0 = coords.waypoints[(i + count - 1) % count];
        glm::vec3 p1 = coords.waypoints[i];
        glm::vec3 p2 = coords.waypoints[(i + 1) % count];
        glm::vec3 p3 = coords.waypoints[(i + 2) % count];

        for (int step = 0; step < samplesPerSegment; ++step) {
            float t = (float)step / samplesPerSegment;
            splinePoints.push_back(catmullRom(p0, p1, p2, p3, t));
            splineTangents.push_back(glm::normalize(catmullRomTangent(p0, p1, p2, p3, t)));
        }
    }

    splineArc.push_back(0.0f);
    for (size_t i = 1; i <= splinePoints.size(); ++i) {
        glm::vec3 delta = splinePoints[i % splinePoints.size()] - splinePoints[i - 1];
        splineArc.push_back(splineArc.back() + glm::length(delta));
    }
    lapLength = splineArc.back();
    sceneMin = sceneMax = splinePoints.front();
    for (const auto& point : splinePoints) {
        sceneMin = glm::min(sceneMin, point);
        sceneMax = glm::max(sceneMax, point);
    }
    hasElevation = sceneMax.y > sceneMin.y;
    sceneMin -= glm::vec3(140,0,140);
    sceneMax += glm::vec3(140,120,140);
}

float wrapSplineDistance(float distance) {
    float d = std::fmod(distance, lapLength);
    if (d < 0.0f) d += lapLength;
    return d < lapLength ? d : 0.0f;
}

glm::vec3 samplePath(float distance, glm::vec3& tangent) {
    float d = wrapSplineDistance(distance);

    auto it = std::upper_bound(splineArc.begin(), splineArc.end(), d);
    size_t index = (size_t)std::max<long>(1, it - splineArc.begin()) - 1;
    index = std::min(index, splinePoints.size() - 1);

    float span = splineArc[index + 1] - splineArc[index];
    float t = span > 0.0f ? (d - splineArc[index]) / span : 0.0f;

    glm::vec3 a = splinePoints[index];
    glm::vec3 b = splinePoints[(index + 1) % splinePoints.size()];
    tangent = glm::normalize(glm::mix(splineTangents[index], splineTangents[(index + 1) % splinePoints.size()], t));
    return glm::mix(a, b, t);
}

float wrapAngle(float angle) {
    while (angle > 3.14159265f) angle -= 2.0f * 3.14159265f;
    while (angle < -3.14159265f) angle += 2.0f * 3.14159265f;
    return angle;
}

glm::vec3 lanePoint(float distance, float laneOffset, glm::vec3* outForward) {
    glm::vec3 tangent;
    glm::vec3 position = samplePath(distance, tangent);
    glm::vec3 forward = glm::normalize(glm::vec3(tangent.x, 0.0f, tangent.z));
    if (outForward) *outForward = forward;
    return position + glm::vec3(-forward.z, 0.0f, forward.x) * laneOffset;
}

float pathCurvature(float distance, float chord) {
    glm::vec3 first, next;
    samplePath(distance, first);
    samplePath(distance + chord, next);
    return wrapAngle(std::atan2(-next.z, next.x) - std::atan2(-first.z, first.x)) / chord;
}

TrackSurface trackSurfaceAt(const glm::vec3& position, float hintDistance) {
    if (lapLength <= 0.0f || isInsidePitLane(position)) return TrackSurface::Asphalt;
    float lateralDistance;
    if (hintDistance >= 0.0f) {
        nearestSplineDistanceNear(position, hintDistance, &lateralDistance);
    } else {
        nearestSplineDistance(position, &lateralDistance);
    }
    if (lateralDistance <= trackHalfWidth) return TrackSurface::Asphalt;
    return lateralDistance <= trackHalfWidth + KERB_WIDTH ? TrackSurface::Kerb : TrackSurface::OffTrack;
}

float nearestSplineDistance(const glm::vec3& position, float* lateralDistance) {
    float bestDistance = 0.0f;
    float bestSquared = std::numeric_limits<float>::max();
    glm::vec2 point(position.x, position.z);
    for (size_t i = 0; i < splinePoints.size(); ++i) {
        const auto& start = splinePoints[i];
        const auto& end = splinePoints[(i + 1) % splinePoints.size()];
        glm::vec2 offset = point - glm::vec2(start.x, start.z);
        glm::vec2 segment(end.x - start.x, end.z - start.z);
        float lengthSquared = glm::dot(segment, segment);
        if (lengthSquared <= 0.0f) continue;
        float fraction = glm::clamp(glm::dot(offset, segment) / lengthSquared, 0.0f, 1.0f);
        glm::vec2 error = offset - fraction * segment;
        float squared = glm::dot(error, error);
        if (squared < bestSquared) {
            bestSquared = squared;
            bestDistance = glm::mix(splineArc[i], splineArc[i + 1], fraction);
        }
    }
    if (lateralDistance) *lateralDistance = std::sqrt(bestSquared);
    return lapLength > 0.0f ? wrapSplineDistance(bestDistance) : 0.0f;
}

float nearestSplineDistanceNear(const glm::vec3& position, float hintDistance, float* lateralDistance, int window, float maxLateral) {
    if (splinePoints.empty() || lapLength <= 0.0f) {
        if (lateralDistance) *lateralDistance = 0.0f;
        return 0.0f;
    }
    float d = wrapSplineDistance(hintDistance);
    auto it = std::upper_bound(splineArc.begin(), splineArc.end(), d);
    int center = static_cast<int>(std::max<long>(1, it - splineArc.begin()) - 1);
    int count = static_cast<int>(splinePoints.size());

    float bestDistance = 0.0f;
    float bestSquared = std::numeric_limits<float>::max();
    glm::vec2 point(position.x, position.z);
    for (int offset = -window; offset <= window; ++offset) {
        int i = (center + offset) % count;
        if (i < 0) i += count;
        const auto& start = splinePoints[i];
        const auto& end = splinePoints[(i + 1) % count];
        glm::vec2 diff = point - glm::vec2(start.x, start.z);
        glm::vec2 segment(end.x - start.x, end.z - start.z);
        float lengthSquared = glm::dot(segment, segment);
        if (lengthSquared <= 0.0f) continue;
        float fraction = glm::clamp(glm::dot(diff, segment) / lengthSquared, 0.0f, 1.0f);
        glm::vec2 error = diff - fraction * segment;
        float squared = glm::dot(error, error);
        if (squared < bestSquared) {
            bestSquared = squared;
            bestDistance = glm::mix(splineArc[i], splineArc[i + 1], fraction);
        }
    }
    if (bestSquared > maxLateral * maxLateral) {
        return nearestSplineDistance(position, lateralDistance);
    }
    if (lateralDistance) *lateralDistance = std::sqrt(bestSquared);
    return wrapSplineDistance(bestDistance);
}

void initDrsZone() {
    if (lapLength <= 0.0f) return;
    mainStraightDrs = {
        nearestSplineDistance(coords.drsDetection) / lapLength,
        nearestSplineDistance(coords.drsStart) / lapLength,
        nearestSplineDistance(coords.drsEnd) / lapLength
    };
}

