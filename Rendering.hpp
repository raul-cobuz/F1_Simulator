#pragma once

#include "GameTypes.hpp"

void resetTrackEffects();
void initTrackLights();
void initLighting();
void updateLighting(const glm::mat4& viewMatrix);
void initPineCulling();
glm::vec3 currentLightDirection();
glm::vec3 currentFogColor();
void updateSky(float dt);
void updateLightSpaceMatrix();
bool checkFramebufferComplete(const char* label);
void initShadowResources();
void initRain();
void spawnRainParticle(const glm::vec3& position, const glm::vec3& velocity, float life, float size, float kind);
void updateRainParticles(float dt);
void initSkybox();
void drawFullscreenQuad();
void destroyPostProcessFBOs();
void createPostProcessFBOs(int width, int height);
void initPostProcessQuad();
void postProcess();
void renderSkybox(const glm::mat4& cameraView);
void updateRain(float dt);
void initOpenGLState();
void initShaders();
void destroyOcclusionResources();
void initUniforms();
void renderShadowPass();
void renderRain();
void renderRainParticles();
RacingLineMesh buildRacingLine(const CarState& car, float wetness);
void initRacingLine();
void renderRacingLine();
void renderScene(float dt);
