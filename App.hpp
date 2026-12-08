#pragma once

#include "Camera.hpp"
#include "Shader.hpp"
#include "GameTypes.hpp"

#include <GLFW/glfw3.h>

GLenum glCheckError_(const char *file, int line);
#define glCheckError() glCheckError_(__FILE__, __LINE__)
void updateProjection(int width, int height);
void windowResizeCallback(GLFWwindow* window, int width, int height);
void mouseCallback(GLFWwindow* window, double xpos, double ypos);
void keyboardCallback(GLFWwindow* window, int key, int scancode, int action, int mode);
void initOpenGLWindow();
void setWindowCallbacks();
const char* currentModeLabel();
bool cameraBlocked(const glm::vec3& position);
void moveCameraStep(gps::MOVE_DIRECTION direction, float distance);
void processMovement(float dt);
void chaseDesired(const CarState& state, glm::vec3& position, glm::vec3& target);
void snapChaseCamera();
void cycleFollowView();
void toggleCameraTour();
void updateChaseCamera(float dt);
void updateOnboardCamera(float dt);
void updateCamera(float dt);
void updateRaceAudio(float dt);
void cleanup();
