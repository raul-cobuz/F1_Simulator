#pragma once

#include "GameTypes.hpp"

void loadSceneCoords();
glm::vec3 catmullRom(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t);
glm::vec3 catmullRomTangent(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t);
extern bool hasElevation;
void buildPath();
float wrapSplineDistance(float distance);
glm::vec3 samplePath(float distance, glm::vec3& tangent);
float wrapAngle(float angle);
glm::vec3 lanePoint(float distance, float laneOffset, glm::vec3* outForward = nullptr);
float pathCurvature(float distance, float chord);
TrackSurface trackSurfaceAt(const glm::vec3& position, float hintDistance = -1.0f);
float nearestSplineDistance(const glm::vec3& position, float* lateralDistance = nullptr);
float nearestSplineDistanceNear(const glm::vec3& position, float hintDistance, float* lateralDistance = nullptr, int window = 20, float maxLateral = 25.0f);
void initDrsZone();
