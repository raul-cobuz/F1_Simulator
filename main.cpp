#if defined (__APPLE__)
    #define GLFW_INCLUDE_GLCOREARB
    #define GL_SILENCE_DEPRECATION
#else
    #define GLEW_STATIC
    #include <GL/glew.h>
#endif

#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Window.h"
#include "Shader.hpp"
#include "Camera.hpp"
#include "Model3D.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>
#include "json.hpp"
using json = nlohmann::json;

const int MAX_POINT_LIGHTS = 6;
const int TRACK_LIGHT_COUNT = 120;
const int LIGHT_TILE_X = 16;
const int LIGHT_TILE_Y = 10;
const int MAX_TILE_LIGHTS = 32;
const int SHADOW_SIZE = 2048;
const int RAIN_COUNT = 2000;
const float CAR_SPEED = 49.5f;
const float WHEEL_RADIUS = 0.36f;
const float CAMERA_RADIUS = 0.6f;
const float CAR_COLLISION_RADIUS = 1.1f;
const float DRIVE_MAX_SPEED = 55.0f;
const float DRIVE_REVERSE_SPEED = 8.0f;
const float DRIVE_ACCEL = 14.0f;
const float DRIVE_REVERSE_ACCEL = 12.0f;
const float DRIVE_BRAKE = 26.0f;
const float DRIVE_DRAG = 4.0f;
const float DRIVE_HANDBRAKE_DRAG = 12.0f;
const float REVERSE_ENGAGE_DELAY = 0.2f;
const float AI_ACCEL = 16.5f;
const float AI_BRAKE = 28.0f;
const float FIXED_DT = 1.0f / 120.0f;

const glm::vec3 SCENE_MIN(-230.0f, 0.0f, -150.0f);
const glm::vec3 SCENE_MAX(240.0f, 120.0f, 90.0f);

struct Aabb {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
};

struct PointLight {
    glm::vec3 position;
    glm::vec3 color;
    float radius;
};

struct SceneCoords {
    glm::vec3 carStart{0.0f, 0.0f, 40.0f};
    glm::vec3 carForward{1.0f, 0.0f, 0.0f};
    glm::vec3 wheelAxle{0.0f, 0.0f, 1.0f};
    std::array<glm::vec3, MAX_POINT_LIGHTS> lightHeads{{
        {110.0049f, 18.3f, -84.5847f},
        {39.6842f, 18.3f, -69.2822f},
        {-42.9136f, 18.3f, -20.8174f},
        {-130.7782f, 18.3f, -61.3689f},
        {-167.6293f, 18.3f, -34.8953f},
        {-153.2566f, 18.3f, 21.6330f}
    }};
    std::array<glm::vec3, 4> wheelCenters{{
        {1.5f, 0.36f, -0.95f},
        {1.5f, 0.36f, 0.95f},
        {-1.5f, 0.36f, -0.95f},
        {-1.5f, 0.36f, 0.95f}
    }};
    std::vector<glm::vec3> waypoints;
};

struct SceneAsset {
    std::string name;
    gps::Model3D model;
    glm::mat4 transform{1.0f};
};

gps::Window myWindow;
gps::Shader sceneShader;
gps::Shader depthShader;
gps::Shader rainShader;
gps::Shader rainParticleShader;
gps::Shader skyboxShader;
gps::Camera myCamera(glm::vec3(26.0f, 4.0f, 46.0f), glm::vec3(0.0f, 1.0f, 40.0f), glm::vec3(0.0f, 1.0f, 0.0f));

glm::mat4 view;
glm::mat4 projection;

GLint modelLoc;
GLint viewLoc;
GLint projectionLoc;
GLint normalMatrixLoc;
GLint viewPosLoc;
GLint flatShadingLoc;
GLint accentColorLoc;
GLint accentMixLoc;
GLint emissiveColorLoc;
GLint ambientColorLoc;
GLint dirLightDirectionLoc;
GLint dirLightColorLoc;
GLint spotLightPosLoc;
GLint spotLightDirectionLoc;
GLint spotLightColorLoc;
GLint spotInnerCosLoc;
GLint spotOuterCosLoc;
GLint lightSpaceMatrixLoc;
GLint fogColorLoc;
GLint fogDensityLoc;
GLint fogEnabledLoc;
GLint wetnessLoc;
GLint depthModelLoc;
GLint depthLightSpaceLoc;
GLint rainViewProjectionLoc;
GLint skyboxProjectionLoc;
GLint skyboxViewLoc;
GLint skySunDirLoc;
GLint skyMoonDirLoc;
GLint skyHorizonLoc;
GLint skyMoonColorLoc;
GLint skyTimeLoc;
GLint skyCloudTimeLoc;
GLint skyStarRotationLoc;
GLint skyPollutionLoc;

const int CAR_COUNT = 4;
const glm::vec3 PIT_BOX_CENTER(18.0f, 0.0f, 53.5f);
const float PIT_STOP_DURATION = 2.8f;
struct TireCompoundInfo {
    const char* name;
    glm::vec3 color;
    // Grip at 0%, 10%, 35%, 60% and 100% surface water.
    std::array<float, 5> grip;
    float serviceDistance; // metres at nominal load
};

const std::array<TireCompoundInfo, 5> TIRE_COMPOUNDS{{
    {"Soft (Red)",      {1.00f, 0.14f, 0.12f}, {1.10f, 0.98f, 0.56f, 0.27f, 0.13f},  6500.0f},
    {"Medium (Yellow)", {1.00f, 0.84f, 0.06f}, {1.00f, 0.92f, 0.53f, 0.25f, 0.12f}, 10000.0f},
    {"Hard (White)",    {0.94f, 0.96f, 1.00f}, {0.93f, 0.86f, 0.50f, 0.23f, 0.11f}, 15500.0f},
    {"Inter (Green)",   {0.12f, 0.90f, 0.34f}, {0.80f, 0.98f, 0.99f, 0.89f, 0.40f}, 10000.0f},
    {"Wet (Blue)",      {0.12f, 0.45f, 1.00f}, {0.65f, 0.73f, 0.82f, 0.89f, 0.86f}, 11000.0f}
}};

float surfaceGrip(const TireCompoundInfo& tire, float wetness) {
    constexpr std::array<float, 5> water{{0.0f, 0.10f, 0.35f, 0.60f, 1.0f}};
    for (size_t i = 1; i < water.size(); ++i) {
        if (wetness <= water[i]) {
            float t = glm::smoothstep(water[i - 1], water[i], wetness);
            return glm::mix(tire.grip[i - 1], tire.grip[i], t);
        }
    }
    return tire.grip.back();
}

struct CarSnapshot {
    glm::vec3 position{0.0f};
    float yaw = 0.0f;
    float roll = 0.0f;
    float pitch = 0.0f;
    float steerAngle = 0.0f;
    float wheelSpin = 0.0f;
};

enum class PitRoute { Racing, Entering, Leaving };

struct CarState {
    glm::mat4 pose{1.0f};
    glm::mat4 renderPose{1.0f};
    glm::mat4 bodyTransform{1.0f};
    std::array<glm::mat4, 4> wheelTransforms{};
    glm::vec3 accentColor{1.0f};
    glm::vec3 velocity{0.0f};
    float accentMix = 0.0f;
    float laneOffset = 0.0f;
    float laneNudge = 0.0f;
    float speed = CAR_SPEED;
    float cruiseSpeed = CAR_SPEED;
    float distance = 0.0f;
    float yaw = 0.0f;
    float wheelSpin = 0.0f;
    float steerAngle = 0.0f;
    float roll = 0.0f;
    float pitch = 0.0f;
    float scale = 1.0f;
    float laneVelocity = 0.0f;
    float aiLane = 0.0f;
    float overtakeTimer = 0.0f;
    float overtakeLane = 0.0f;
    int overtakeTarget = -1;
    float defendTimer = 0.0f;
    float defendCooldown = 0.0f;
    float defendLane = 0.0f;
    float reverseHoldTime = 0.0f;
    bool reverseArmed = false;
    bool manual = false;
    int liveryIndex = 0;
    int tireCompound = 0;
    int nextTireCompound = 1;
    PitRoute pitRoute = PitRoute::Racing;
    glm::vec3 pitEntryPos{0.0f};
    float pitMergeDistance = 0.0f;
    bool pitStopActive = false;
    bool pitStopTireChanged = false;
    float pitStopTimer = 0.0f;
    float pitStopCooldown = 0.0f;
    float tireWear = 0.0f;
    int pitStopsCompleted = 0;
    glm::vec3 pitStartPos{0.0f};
    float pitStartYaw = 0.0f;
    CarSnapshot prev;
};

float tireGrip(const CarState& car, float wetness) {
    return surfaceGrip(TIRE_COMPOUNDS[car.tireCompound], wetness)
         * (1.0f - 0.32f * glm::smoothstep(0.15f, 1.0f, car.tireWear));
}

void wearTires(CarState& car, float wetness, float distance, float load) {
    const auto& tire = TIRE_COMPOUNDS[car.tireCompound];
    float mismatch = std::max(0.0f, 1.0f - surfaceGrip(tire, wetness));
    float wear = distance * (1.0f + 2.0f * mismatch + glm::clamp(load, 0.0f, 2.0f));
    car.tireWear = std::min(1.0f, car.tireWear + wear / tire.serviceDistance);
}

struct CarSetup {
    float speed;
    float laneOffset;
    float gridOffset;
    glm::vec3 accentColor;
    float accentMix;
    int liveryIndex;
    int tireCompound;
};

const std::array<CarSetup, CAR_COUNT> CAR_SETUPS{{
    {49.8f, -1.4f,   0.0f, {1.0f, 1.0f, 1.0f}, 0.0f, 0, 0},
    {48.2f,  1.4f, -14.0f, {1.0f, 1.0f, 1.0f}, 0.0f, 1, 1},
    {51.8f, -3.8f, -28.0f, {1.0f, 1.0f, 1.0f}, 0.0f, 2, 2},
    {50.5f,  3.8f, -42.0f, {0.08f, 0.78f, 0.48f}, 0.55f, 1, 3}
}};

SceneCoords coords;
std::vector<std::unique_ptr<SceneAsset>> sceneAssets;
std::array<std::unique_ptr<SceneAsset>, 3> carBodies;
std::array<std::unique_ptr<SceneAsset>, 4> carWheels;
std::unique_ptr<SceneAsset> crowdAsset;
std::unique_ptr<SceneAsset> billboardsAsset;
std::unique_ptr<SceneAsset> treesAsset;
std::unique_ptr<SceneAsset> containersAsset;
std::unique_ptr<SceneAsset> towerAsset;
std::unique_ptr<SceneAsset> pineTreeAsset;
std::unique_ptr<SceneAsset> pitBoxAsset;
std::unique_ptr<SceneAsset> pitMechanicAsset;
std::array<CarState, CAR_COUNT> cars;
int focusedCar = 0;
bool carsMoving = true;
float aiPace = 1.00f;
std::vector<Aabb> colliders;
std::vector<glm::vec3> splinePoints;
std::vector<glm::vec3> splineTangents;
std::vector<float> splineArc;
float lapLength = 0.0f;

glm::vec3 moonDirection = glm::normalize(glm::vec3(0.25f, -0.9f, 0.2f));
glm::vec3 moonDirToSky = -moonDirection;
glm::vec3 sunDirection = glm::normalize(glm::vec3(0.0f, -1.0f, 0.0f));
const glm::vec3 moonColor(0.55f, 0.62f, 0.85f);
float skyTime = 0.5f;                 // hours, 0..24 (0.5 = night, matching the original lighting)
bool skyAnimated = false;
float skyTimeScale = 0.08f;           // hours per second when animated
float dayFactor = 0.0f;
float cloudTime = 0.0f;
const glm::vec3 fogColor(0.004f, 0.008f, 0.02f);
float fogDensity = 0.0022f;
bool fogEnabled = true;
glm::mat4 lightSpaceMatrix(1.0f);
GLuint shadowFBO = 0;
GLuint shadowMap = 0;

gps::Shader blurShader;
gps::Shader postShader;
gps::Shader ssrShader;
gps::Shader taaShader;
gps::Shader volumetricShader;
bool bloomEnabled = true;
float bloomStrength = 1.0f;
float exposure = 1.0f;
bool ssrEnabled = true;
bool taaEnabled = true;
bool lightShaftsEnabled = true;
bool parallaxEnabled = true;
float motionBlurStrength = 0.4f;
float lightShaftStrength = 0.8f;
int fbWidth = 1280;
int fbHeight = 800;

GLuint hdrFBO = 0;
GLuint hdrColorTex = 0;
GLuint hdrBrightTex = 0;
GLuint hdrDepthTex = 0;
GLuint ssrFBO = 0;
GLuint ssrTex = 0;
GLuint taaFBO[2] = {0, 0};
GLuint taaTex[2] = {0, 0};
GLuint volFBO = 0;
GLuint volTex = 0;
int volWidth = 640;
int volHeight = 400;
int taaWrite = 0;
int taaRead = 0;
bool taaFirstFrame = true;
glm::mat4 renderProjection(1.0f);
glm::mat4 prevViewProjection(1.0f);
GLuint blurFBO[2] = {0, 0};
GLuint blurTex[2] = {0, 0};
GLuint quadVAO = 0;
GLuint quadVBO = 0;
GLint blurHorizontalLoc = -1;
GLint blurImageLoc = -1;
GLint postSceneLoc = -1;
GLint postBloomLoc = -1;
GLint postExposureLoc = -1;
GLint postBloomStrengthLoc = -1;
GLint postShaftLoc = -1;
GLint postDepthLoc = -1;
GLint postInvViewProjectionLoc = -1;
GLint postPrevViewProjectionLoc = -1;
GLint postMotionBlurLoc = -1;
GLint postShaftStrengthLoc = -1;
GLint parallaxStrengthLoc = -1;
GLint ssrSceneLoc = -1;
GLint ssrDepthLoc = -1;
GLint ssrViewProjectionLoc = -1;
GLint ssrInvViewProjectionLoc = -1;
GLint ssrViewLoc = -1;
GLint ssrCameraPosLoc = -1;
GLint ssrSkyColorLoc = -1;
GLint ssrWetnessLoc = -1;
GLint taaCurrentLoc = -1;
GLint taaHistoryLoc = -1;
GLint taaDepthLoc = -1;
GLint taaInvViewProjectionLoc = -1;
GLint taaPrevViewProjectionLoc = -1;
GLint taaBlendLoc = -1;
GLint volDepthLoc = -1;
GLint volShadowLoc = -1;
GLint volInvViewProjectionLoc = -1;
GLint volLightSpaceLoc = -1;
GLint volCameraPosLoc = -1;
GLint volLightColorLoc = -1;
GLint volDensityLoc = -1;
GLint sceneUseInstancingLoc = -1;
GLint depthUseInstancingLoc = -1;
std::vector<glm::mat4> pineInstances;

// Forward+ lighting: per-tile light lists built on the CPU, read from SSBOs in scene.frag.
bool trackLightsEnabled = true;
std::vector<PointLight> trackLights;
std::vector<glm::vec4> lightPosRadius;
std::vector<glm::vec4> lightColorIntensity;
std::vector<int> tileCounts(LIGHT_TILE_X * LIGHT_TILE_Y, 0);
std::vector<int> tileIndices(LIGHT_TILE_X * LIGHT_TILE_Y * MAX_TILE_LIGHTS, 0);
GLuint lightPosSSBO = 0;
GLuint lightColorSSBO = 0;
GLuint tileCountSSBO = 0;
GLuint tileIndexSSBO = 0;
GLint sceneTileGridLoc = -1;
GLint sceneTilePixelSizeLoc = -1;

// GPU-driven pine culling.
gps::Shader cullShader;
GLuint pineAllInstanceVBO = 0;
GLuint pineVisibleVBO = 0;
GLuint pineDrawArgs = 0;
GLsizei pineCullCount = 0;
GLint cullViewProjectionLoc = -1;
GLint cullInstanceCountLoc = -1;
GLint cullSphereCenterLoc = -1;
GLint cullSphereRadiusLoc = -1;
int visiblePineCount = 0;
float pineCountTimer = 0.0f;

GLuint rainVAO = 0;
GLuint rainVBO = 0;
GLuint skyboxVAO = 0;
GLuint skyboxVBO = 0;
std::vector<glm::vec3> rainDrops;
std::vector<float> rainSpeeds;
std::vector<float> rainVertices;

// Rain interaction: splashes, tire spray and track wetness.
const int MAX_RAIN_PARTICLES = 1200;
struct RainParticle {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float life = 0.0f;
    float maxLife = 1.0f;
    float size = 0.3f;
    float kind = 0.0f; // 0 = splash, 1 = tire spray
};
std::vector<RainParticle> rainParticles;
int rainParticleCursor = 0;
std::array<float, CAR_COUNT> sprayAccumulator{};
GLuint rainParticleVAO = 0;
GLuint rainParticleVBO = 0;
GLint rainParticleViewProjectionLoc = -1;
std::mt19937 rng(2024);
std::uniform_real_distribution<float> random01(0.0f, 1.0f);

GLboolean pressedKeys[1024];
float lastFrameTime = 0.0f;
float deltaTime = 0.0f;
float cameraSpeed = 28.0f;
float mouseSensitivity = 0.12f;
bool firstMouse = true;
double lastMouseX = 0.0;
double lastMouseY = 0.0;
double ignoreMouseUntil = 0.0;
bool cursorDisabled = true;
bool cameraTour = false;
bool chaseCamera = false;
bool driveMode = false;
glm::vec3 chasePosition(0.0f);
glm::vec3 chaseTarget(0.0f);
float tourTime = 0.0f;
bool floodlightsEnabled = true;
bool spotlightsEnabled = true;
bool moonEnabled = true;
bool rainEnabled = true;
bool flatShading = false;
GLenum polygonMode = GL_FILL;
bool showUI = true;
float trackWetness = 0.0f;

void enterDriveMode();
void exitDriveMode();
void resetFocusedCar();
void startPitStop(int carIndex, bool snapToBox);
void resetPitState(int carIndex);
bool isInsidePitBox(const glm::vec3& pos);
bool isInsidePitLane(const glm::vec3& pos);
void snapChaseCamera();
void toggleChaseCamera();
void toggleCameraTour();
void createPostProcessFBOs(int width, int height);
void destroyPostProcessFBOs();

GLenum glCheckError_(const char *file, int line)
{
    GLenum errorCode;
    while ((errorCode = glGetError()) != GL_NO_ERROR) {
        std::string error;
        switch (errorCode) {
            case GL_INVALID_ENUM: error = "INVALID_ENUM"; break;
            case GL_INVALID_VALUE: error = "INVALID_VALUE"; break;
            case GL_INVALID_OPERATION: error = "INVALID_OPERATION"; break;
            case GL_OUT_OF_MEMORY: error = "OUT_OF_MEMORY"; break;
            case GL_INVALID_FRAMEBUFFER_OPERATION: error = "INVALID_FRAMEBUFFER_OPERATION"; break;
        }
        std::cout << error << " | " << file << " (" << line << ")" << std::endl;
    }
    return errorCode;
}
#define glCheckError() glCheckError_(__FILE__, __LINE__)

void updateProjection(int width, int height) {
    projection = glm::perspective(glm::radians(60.0f), (float)width / (float)height, 0.1f, 2000.0f);
    sceneShader.useShaderProgram();
    glUniformMatrix4fv(projectionLoc, 1, GL_FALSE, glm::value_ptr(projection));
}

void windowResizeCallback(GLFWwindow* window, int width, int height) {
    if (width == 0 || height == 0) return;
    myWindow.setWindowDimensions({width, height});
    glViewport(0, 0, width, height);
    updateProjection(width, height);
    fbWidth = width;
    fbHeight = height;
    createPostProcessFBOs(width, height);
}

void mouseCallback(GLFWwindow* window, double xpos, double ypos) {
    if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse) return;
    if (!cursorDisabled || !glfwGetWindowAttrib(window, GLFW_FOCUSED)) {
        firstMouse = true;
        return;
    }

    if (firstMouse) {
        lastMouseX = xpos;
        lastMouseY = ypos;
        firstMouse = false;
        return;
    }

    double dx = xpos - lastMouseX;
    double dy = ypos - lastMouseY;
    lastMouseX = xpos;
    lastMouseY = ypos;

    if (glfwGetTime() < ignoreMouseUntil) return;
    if (std::abs(dx) > 120.0 || std::abs(dy) > 120.0) return;

    if (cameraTour) {
        cameraTour = false;
        return;
    }

    myCamera.rotate((float)(-dy * mouseSensitivity), (float)(dx * mouseSensitivity));
}

void keyboardCallback(GLFWwindow* window, int key, int scancode, int action, int mode) {
    if (key >= 0 && key < 1024) {
        pressedKeys[key] = action != GLFW_RELEASE;
    }

    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_ESCAPE) {
        glfwSetWindowShouldClose(window, GL_TRUE);
        return;
    }

    if (key == GLFW_KEY_H) {
        showUI = !showUI;
        cursorDisabled = !showUI;
        glfwSetInputMode(window, GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        firstMouse = true;
        ignoreMouseUntil = glfwGetTime() + 0.25;
        if (showUI) std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
        std::cout << "UI: " << (showUI ? "visible" : "hidden") << std::endl;
        return;
    }

    if (showUI && key != GLFW_KEY_1 && key != GLFW_KEY_2 && key != GLFW_KEY_3 && key != GLFW_KEY_4) return;

    switch (key) {
        case GLFW_KEY_TAB:
            cursorDisabled = !cursorDisabled;
            glfwSetInputMode(window, GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
            firstMouse = true;
            ignoreMouseUntil = glfwGetTime() + 0.25;
            break;
        case GLFW_KEY_SPACE:
            carsMoving = !carsMoving;
            std::cout << "Cars: " << (carsMoving ? "moving" : "paused") << std::endl;
            break;
        case GLFW_KEY_C:
            if (driveMode) {
                exitDriveMode();
                std::cout << "Drive mode: off" << std::endl;
            } else {
                enterDriveMode();
                std::cout << "Drive mode: on (car " << focusedCar + 1 << ")" << std::endl;
            }
            break;
        case GLFW_KEY_V:
            toggleChaseCamera();
            break;
        case GLFW_KEY_T:
            skyTime = skyTime < 5.0f ? 6.2f : (skyTime < 10.0f ? 12.0f : (skyTime < 16.0f ? 18.3f : 0.5f));
            std::cout << "Sky time: " << skyTime << " h" << std::endl;
            break;
        case GLFW_KEY_B:
            if (driveMode) {
                std::cout << "Exit drive mode to switch car" << std::endl;
            } else {
                focusedCar = (focusedCar + 1) % CAR_COUNT;
                if (chaseCamera) snapChaseCamera();
                std::cout << "Spotlight car: " << focusedCar + 1 << "/" << CAR_COUNT << std::endl;
            }
            break;
        case GLFW_KEY_R:
            resetFocusedCar();
            std::cout << "Car reset" << std::endl;
            break;
        case GLFW_KEY_E:
        case GLFW_KEY_G: {
            CarState& focus = cars[focusedCar];
            glm::vec3 pos(focus.pose[3]);
            if (!focus.pitStopActive) {
                if (key == GLFW_KEY_G || isInsidePitLane(pos) || glm::distance(glm::vec2(pos.x, pos.z), glm::vec2(PIT_BOX_CENTER.x, PIT_BOX_CENTER.z)) < 26.0f) {
                    startPitStop(focusedCar, !isInsidePitBox(pos));
                } else {
                    std::cout << "Drive into the Pit Box in front of the Pit Building (or press G to send car to Pit Box)" << std::endl;
                }
            }
            break;
        }
        case GLFW_KEY_P:
            toggleCameraTour();
            break;
        case GLFW_KEY_1:
            polygonMode = GL_FILL;
            glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
            break;
        case GLFW_KEY_2:
            polygonMode = GL_LINE;
            glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
            break;
        case GLFW_KEY_3:
            polygonMode = GL_POINT;
            glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
            glPointSize(3.0f);
            break;
        case GLFW_KEY_4:
            flatShading = !flatShading;
            std::cout << "Shading: " << (flatShading ? "flat" : "smooth") << std::endl;
            break;
        case GLFW_KEY_K:
            floodlightsEnabled = !floodlightsEnabled;
            std::cout << "Floodlights: " << (floodlightsEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_L:
            spotlightsEnabled = !spotlightsEnabled;
            std::cout << "Car spotlight: " << (spotlightsEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_Z:
            cars[focusedCar].scale = std::max(0.5f, cars[focusedCar].scale - 0.1f);
            std::cout << "Car scale: " << cars[focusedCar].scale << std::endl;
            break;
        case GLFW_KEY_X:
            cars[focusedCar].scale = std::min(2.0f, cars[focusedCar].scale + 0.1f);
            std::cout << "Car scale: " << cars[focusedCar].scale << std::endl;
            break;
        case GLFW_KEY_F:
            fogEnabled = !fogEnabled;
            std::cout << "Fog: " << (fogEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_EQUAL:
            fogDensity = std::min(fogDensity + 0.0005f, 0.01f);
            std::cout << "Fog density: " << fogDensity << std::endl;
            break;
        case GLFW_KEY_MINUS:
            fogDensity = std::max(fogDensity - 0.0005f, 0.0f);
            std::cout << "Fog density: " << fogDensity << std::endl;
            break;
        case GLFW_KEY_O:
            bloomEnabled = !bloomEnabled;
            std::cout << "Bloom: " << (bloomEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_LEFT_BRACKET:
            exposure = std::max(0.2f, exposure - 0.1f);
            std::cout << "Exposure: " << exposure << std::endl;
            break;
        case GLFW_KEY_RIGHT_BRACKET:
            exposure = std::min(4.0f, exposure + 0.1f);
            std::cout << "Exposure: " << exposure << std::endl;
            break;
        default:
            break;
    }
}

void loadSceneCoords() {
    std::ifstream file("models/f1_circuit/scene_coords.json");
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

        if (j.contains("car_start_gl")) coords.carStart = get_vec3(j["car_start_gl"]);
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

void buildPath() {
    splinePoints.clear();
    splineTangents.clear();
    splineArc.clear();
    lapLength = 0.0f;

    size_t count = coords.waypoints.size();
    if (count < 2) return;

    const int samplesPerSegment = 24;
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
}

glm::vec3 samplePath(float distance, glm::vec3& tangent) {
    float d = std::fmod(distance, lapLength);
    if (d < 0.0f) d += lapLength;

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

glm::vec3 lanePoint(float distance, float laneOffset, glm::vec3* outForward = nullptr) {
    glm::vec3 tangent;
    glm::vec3 position = samplePath(distance, tangent);
    glm::vec3 forward = glm::normalize(glm::vec3(tangent.x, 0.0f, tangent.z));
    if (outForward) *outForward = forward;
    return position + glm::vec3(-forward.z, 0.0f, forward.x) * laneOffset;
}

void updateCarTransforms(CarState& state, const glm::mat4& pose, float steerAngle, float wheelSpin) {
    glm::mat4 carScale = glm::scale(glm::mat4(1.0f), glm::vec3(state.scale));
    state.bodyTransform = pose * carScale;

    for (int i = 0; i < 4; ++i) {
        glm::mat4 steer = i < 2
            ? glm::rotate(glm::mat4(1.0f), steerAngle, glm::vec3(0.0f, 1.0f, 0.0f))
            : glm::mat4(1.0f);
        state.wheelTransforms[i] = pose * carScale
            * glm::translate(glm::mat4(1.0f), coords.wheelCenters[i])
            * steer
            * glm::rotate(glm::mat4(1.0f), wheelSpin, coords.wheelAxle);
    }
}

void updateCarTransforms(CarState& state) {
    updateCarTransforms(state, state.pose, state.steerAngle, state.wheelSpin);
}

CarSnapshot captureCarSnapshot(const CarState& state) {
    return {glm::vec3(state.pose[3]), state.yaw, state.roll, state.pitch, state.steerAngle, state.wheelSpin};
}

void syncCarRenderState(CarState& state) {
    state.prev = captureCarSnapshot(state);
    state.renderPose = state.pose;
    updateCarTransforms(state);
}

void snapshotCars() {
    for (CarState& state : cars) {
        state.prev = captureCarSnapshot(state);
    }
}

glm::mat4 buildCarPose(const glm::vec3& pos, float yaw, float roll, float pitch) {
    return glm::translate(glm::mat4(1.0f), pos)
         * glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f))
         * glm::rotate(glm::mat4(1.0f), roll, glm::vec3(1.0f, 0.0f, 0.0f))
         * glm::rotate(glm::mat4(1.0f), pitch, glm::vec3(0.0f, 0.0f, 1.0f));
}

void interpolateCarRenderState(CarState& state, float alpha) {
    glm::vec3 pos = glm::mix(state.prev.position, glm::vec3(state.pose[3]), alpha);
    float yaw = state.prev.yaw + wrapAngle(state.yaw - state.prev.yaw) * alpha;
    float roll = glm::mix(state.prev.roll, state.roll, alpha);
    float pitch = glm::mix(state.prev.pitch, state.pitch, alpha);
    float steer = glm::mix(state.prev.steerAngle, state.steerAngle, alpha);
    float spin = state.prev.wheelSpin + wrapAngle(state.wheelSpin - state.prev.wheelSpin) * alpha;

    state.renderPose = buildCarPose(pos, yaw, roll, pitch);
    updateCarTransforms(state, state.renderPose, steer, spin);
}

float nearestSplineDistance(const glm::vec3& position);

bool isInsidePitBox(const glm::vec3& pos) {
    return pos.x >= 10.5f && pos.x <= 25.5f && pos.z >= 50.0f && pos.z <= 57.0f;
}

bool isInsidePitLane(const glm::vec3& pos) {
    return pos.x >= -58.0f && pos.x <= 58.0f && pos.z >= 47.0f && pos.z <= 58.8f;
}

bool pitOccupied(const CarState& requester) {
    // A player already parked in the box gets serviced before an incoming AI.
    bool playerInBox = requester.manual && isInsidePitBox(glm::vec3(requester.pose[3]));
    for (const CarState& other : cars) {
        if (&other == &requester) continue;
        if ((other.pitRoute != PitRoute::Racing && !playerInBox) || other.pitStopActive ||
            (other.manual && isInsidePitBox(glm::vec3(other.pose[3])))) return true;
    }
    return false;
}

void startPitStop(int carIndex, bool snapToBox) {
    if (carIndex < 0 || carIndex >= CAR_COUNT) return;
    CarState& state = cars[carIndex];
    if (state.pitStopActive || pitOccupied(state)) return;
    state.pitStopActive = true;
    state.pitStopTimer = 0.0f;
    state.pitStopTireChanged = false;
    state.velocity = glm::vec3(0.0f);
    state.speed = 0.0f;
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    if (snapToBox) {
        state.pitStartPos = PIT_BOX_CENTER;
        state.pitStartYaw = 0.0f;
        state.yaw = 0.0f;
        state.pose = buildCarPose(PIT_BOX_CENTER, 0.0f, 0.0f, 0.0f);
        syncCarRenderState(state);
        if (carIndex == focusedCar && chaseCamera) snapChaseCamera();
    } else {
        state.pitStartPos = glm::vec3(state.pose[3].x, 0.0f, state.pose[3].z);
        state.pitStartYaw = state.yaw;
    }
    std::cout << "Pit Stop started for car " << (carIndex + 1)
              << " -> changing to " << TIRE_COMPOUNDS[state.nextTireCompound].name << std::endl;
}

void resetPitState(int carIndex) {
    if (carIndex < 0 || carIndex >= CAR_COUNT) return;
    CarState& state = cars[carIndex];
    state.pitRoute = PitRoute::Racing;
    state.pitStopActive = false;
    state.pitStopTireChanged = false;
    state.pitStopTimer = 0.0f;
    state.pitStopCooldown = 0.0f;
    state.tireWear = 0.0f;
    state.tireCompound = CAR_SETUPS[carIndex].tireCompound;
    state.nextTireCompound = (state.tireCompound + 1) % (int)TIRE_COMPOUNDS.size();
}

void updateCarPitStop(CarState& state, float dt) {
    state.pitStopCooldown = std::max(0.0f, state.pitStopCooldown - dt);
    if (!state.pitStopActive) return;

    state.pitStopTimer += dt;
    float p = glm::clamp(state.pitStopTimer / PIT_STOP_DURATION, 0.0f, 1.0f);
    float align = glm::smoothstep(0.0f, 0.18f, p);
    glm::vec3 pos = glm::mix(state.pitStartPos, PIT_BOX_CENTER, align);
    float yaw = state.pitStartYaw + wrapAngle(0.0f - state.pitStartYaw) * align;

    float jackUp = glm::smoothstep(0.15f, 0.25f, p) * (1.0f - glm::smoothstep(0.74f, 0.84f, p));
    pos.y = 0.085f * jackUp;

    if (p >= 0.62f && !state.pitStopTireChanged) {
        state.tireCompound = state.nextTireCompound;
        state.tireWear = 0.0f;
        state.nextTireCompound = (state.tireCompound + 1) % (int)TIRE_COMPOUNDS.size();
        state.pitStopTireChanged = true;
    }

    state.velocity = glm::vec3(0.0f);
    state.speed = 0.0f;
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.yaw = yaw;
    state.pose = buildCarPose(pos, yaw, 0.0f, 0.0f);
    updateCarTransforms(state);

    if (state.pitStopTimer >= PIT_STOP_DURATION) {
        state.pitStopActive = false;
        state.pitStopTimer = 0.0f;
        state.pitStopCooldown = 6.0f;
        state.pitStopsCompleted++;
        state.pose = buildCarPose(PIT_BOX_CENTER, 0.0f, 0.0f, 0.0f);
        if (!state.manual) {
            state.pitRoute = PitRoute::Leaving;
            state.pitMergeDistance = nearestSplineDistance({82.0f, 0.0f, 40.0f});
            state.aiLane = 4.2f;
            state.laneVelocity = 0.0f;
            state.laneNudge = 0.0f;
            state.speed = 0.0f;
        }
        updateCarTransforms(state);
        std::cout << "Pit Stop complete! Fresh tires fitted: "
                  << TIRE_COMPOUNDS[state.tireCompound].name << std::endl;
    }
}

// Keep each driver's preferred slick when replacing worn tires on a dry track.
int aiPitCompound(int carIndex, float water) {
    int compound = cars[carIndex].tireCompound;
    if (water >= 0.60f) return 4;
    if (water >= 0.10f) return 3;
    return compound < 3 ? compound : std::min(CAR_SETUPS[carIndex].tireCompound, 2);
}

bool needsAiPitStop(int carIndex) {
    const CarState& car = cars[carIndex];
    if (car.tireWear >= 0.80f) return true;
    // A small dead band prevents repeat stops as the track crosses a boundary.
    if (car.tireCompound < 3) return trackWetness > 0.12f;
    if (car.tireCompound == 3) return trackWetness < 0.08f || trackWetness > 0.62f;
    return trackWetness < 0.58f;
}

void updateAiPitRoute(int carIndex, float dt) {
    CarState& car = cars[carIndex];
    bool entering = car.pitRoute == PitRoute::Entering;
    glm::vec3 from = entering ? car.pitEntryPos : PIT_BOX_CENTER;
    glm::vec3 to = entering ? PIT_BOX_CENTER : lanePoint(car.pitMergeDistance, car.aiLane);
    glm::vec3 pos(car.pose[3]);
    float stopX = to.x;
    if (entering && pitOccupied(car)) stopX -= 8.0f;
    float remaining = std::max(0.0f, stopX - pos.x);
    float grip = tireGrip(car, trackWetness);
    float braking = AI_BRAKE * grip;
    float targetSpeed = entering ? std::min(16.0f, std::sqrt(2.0f * braking * remaining)) : 16.0f;
    car.speed += glm::clamp(targetSpeed - car.speed, -braking * dt, AI_ACCEL * grip * dt);
    if (remaining <= 0.001f) car.speed = 0.0f;
    pos.x += std::min(remaining, car.speed * dt);
    // Cross the track edge inside the apron end walls at x = +/-61 m.
    float turnStart = entering ? -58.0f : 23.0f;
    float turnEnd = entering ? -14.0f : 58.0f;
    float t = glm::clamp((pos.x - turnStart) / (turnEnd - turnStart), 0.0f, 1.0f);
    pos.z = glm::mix(from.z, to.z, t * t * (3.0f - 2.0f * t));
    float heading = -std::atan((to.z - from.z) * 6.0f * t * (1.0f - t) / (turnEnd - turnStart));
    car.steerAngle = glm::clamp(wrapAngle(heading - car.yaw) * 3.0f /
                                std::max(car.speed * dt, 0.01f), -0.45f, 0.45f);
    float travelled = glm::distance(pos, glm::vec3(car.pose[3]));
    wearTires(car, trackWetness, travelled, 0.0f);
    car.wheelSpin = std::fmod(car.wheelSpin - travelled / WHEEL_RADIUS, 6.2831853f);
    car.yaw = heading;
    car.pose = buildCarPose(pos, heading, 0.0f, 0.0f);
    updateCarTransforms(car);

    if (pos.x < to.x - 0.001f) return;
    if (entering) {
        car.nextTireCompound = aiPitCompound(carIndex, trackWetness);
        startPitStop(carIndex, false);
    } else {
        car.distance = car.pitMergeDistance;
        car.pitRoute = PitRoute::Racing;
    }
}

void updateCars(float dt) {
    if (splinePoints.size() < 2) return;

    float wheelbase = std::max(0.1f, std::abs(coords.wheelCenters[0].x - coords.wheelCenters[2].x));

    auto sampleCurvatureAt = [](float d, float lane, float chord) -> float {
        glm::vec3 f0, f1;
        lanePoint(d, lane, &f0);
        lanePoint(d + chord, lane, &f1);
        return wrapAngle(std::atan2(-f1.z, f1.x) - std::atan2(-f0.z, f0.x)) / chord;
    };

    for (int i = 0; i < CAR_COUNT; ++i) {
        CarState& state = cars[i];
        if (state.manual) continue;
        if (state.pitStopActive) {
            if (carsMoving) updateCarPitStop(state, dt);
            continue;
        }
        state.pitStopCooldown = std::max(0.0f, state.pitStopCooldown - dt);

        glm::vec3 racePosition(state.pose[3]);
        if (carsMoving && state.pitRoute == PitRoute::Racing && state.pitStopCooldown <= 0.0f &&
            racePosition.x >= -115.0f && racePosition.x <= -90.0f &&
            std::abs(racePosition.z - 40.0f) < 10.0f && needsAiPitStop(i) && !pitOccupied(state)) {
            state.pitRoute = PitRoute::Entering;
            state.pitEntryPos = racePosition;
            state.overtakeTimer = 0.0f;
            state.defendTimer = 0.0f;
        }
        if (state.pitRoute != PitRoute::Racing) {
            if (carsMoving && dt > 0.0f) updateAiPitRoute(i, dt);
            continue;
        }

        const float laneLimit = 5.2f;
        float grip = tireGrip(state, trackWetness);
        float topStraightSpeed = state.cruiseSpeed * aiPace * std::sqrt(grip);

        // Multi-point lookahead curvature & kinematic braking envelope.
        float nearCurvature = sampleCurvatureAt(state.distance, state.aiLane, 6.0f);
        float farCurvature = sampleCurvatureAt(state.distance + 18.0f, state.aiLane, 10.0f);
        float latGrip = (34.5f + 2.0f * i) * grip * aiPace;
        float brakeDecel = AI_BRAKE * grip * aiPace;

        float cornerSpeedLimit = topStraightSpeed * 1.15f;
        const std::array<float, 8> lookaheadOffsets{{0.0f, 8.0f, 16.0f, 26.0f, 38.0f, 52.0f, 68.0f, 86.0f}};
        for (float lookDist : lookaheadOffsets) {
            float k = std::abs(sampleCurvatureAt(state.distance + lookDist, state.aiLane, 6.0f));
            float effK = std::max(0.0f, k - 0.0055f);
            float vCorner = effK > 1e-4f ? std::sqrt(latGrip / effK) : topStraightSpeed * 1.25f;
            float vAllowedNow = std::sqrt(vCorner * vCorner + 2.0f * brakeDecel * lookDist);
            cornerSpeedLimit = std::min(cornerSpeedLimit, vAllowedNow);
        }

        // Apex racing line bias: gently hug the inside of the upcoming corner when clear.
        float targetLane = -2.2f * std::tanh(85.0f * glm::mix(nearCurvature, farCurvature, 0.4f));

        glm::vec3 selfPos(state.pose[3]);
        glm::vec3 forward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
        glm::vec3 right(std::sin(state.yaw), 0.0f, std::cos(state.yaw));

        float aheadGap = 1e9f, aheadLat = 0.0f, aheadSpeed = 0.0f;
        int aheadIndex = -1;
        float behindGap = -1e9f, behindLat = 0.0f, behindSpeed = 0.0f;
        bool sideBlockedLeft = false;
        bool sideBlockedRight = false;
        float sideCarLane = 0.0f;
        bool hasSideCar = false;

        for (int j = 0; j < CAR_COUNT; ++j) {
            if (j == i) continue;
            glm::vec3 otherPos(cars[j].pose[3]);
            if (cars[j].pitStopActive || isInsidePitLane(otherPos)) continue;

            glm::vec3 delta = otherPos - selfPos;
            float gap = glm::dot(delta, forward);
            float lat = glm::dot(delta, right);
            if (std::abs(lat) > 7.5f || std::abs(gap) > 48.0f) continue;

            glm::vec3 otherForward(std::cos(cars[j].yaw), 0.0f, -std::sin(cars[j].yaw));
            float otherSpeedAlong = cars[j].manual
                ? glm::dot(cars[j].velocity, forward)
                : cars[j].speed * glm::dot(otherForward, forward);

            if (gap > -4.2f && gap < 4.5f && std::abs(lat) < 2.7f) {
                hasSideCar = true;
                sideCarLane = glm::clamp(state.aiLane + lat, -laneLimit, laneLimit);
            }
            if (gap > -4.5f && gap < 24.0f) {
                if (lat < -1.4f && lat > -5.2f) sideBlockedLeft = true;
                if (lat >  1.4f && lat <  5.2f) sideBlockedRight = true;
            }
            if (gap > 0.0f && gap < aheadGap && std::abs(lat) < 3.2f) {
                aheadGap = gap;
                aheadLat = lat;
                aheadSpeed = otherSpeedAlong;
                aheadIndex = j;
            }
            if (gap < 0.0f && gap > behindGap && std::abs(lat) < 3.6f) {
                behindGap = gap;
                behindLat = lat;
                behindSpeed = otherSpeedAlong;
            }
        }

        // Slipstream (drafting boost) behind an AI or the player's car on straights/fast sections.
        float slipstreamBoost = 0.0f;
        if (aheadIndex >= 0 && aheadGap > 2.2f && aheadGap < 34.0f && std::abs(aheadLat) < 2.4f) {
            float draftDist = 1.0f - glm::clamp((aheadGap - 3.0f) / 31.0f, 0.0f, 1.0f);
            float draftAlign = 1.0f - glm::clamp(std::abs(aheadLat) / 2.4f, 0.0f, 1.0f);
            float straightMask = 1.0f - glm::smoothstep(0.009f, 0.022f, std::abs(nearCurvature));
            slipstreamBoost = draftDist * draftAlign * straightMask * 5.2f * aiPace;
        }

        float desiredSpeed = std::min(topStraightSpeed + slipstreamBoost, cornerSpeedLimit);

        // Decisive Overtake: pick a free lateral corridor early and pass without dragging behind.
        state.overtakeTimer = std::max(0.0f, state.overtakeTimer - dt);
        if (state.overtakeTimer > 0.0f) {
            targetLane = state.overtakeLane;
            desiredSpeed = std::min(cornerSpeedLimit, std::max(desiredSpeed, topStraightSpeed + 3.2f * aiPace));
            if (state.overtakeTarget >= 0 && state.overtakeTarget < CAR_COUNT) {
                glm::vec3 targetPos(cars[state.overtakeTarget].pose[3]);
                float passedGap = glm::dot(targetPos - selfPos, forward);
                if (passedGap < -4.8f || passedGap > 38.0f || isInsidePitLane(targetPos)) {
                    state.overtakeTimer = 0.0f;
                }
            }
        } else if (aheadIndex >= 0 && aheadGap < 36.0f && std::abs(aheadLat) < 2.35f && aheadSpeed < desiredSpeed + 1.0f) {
            float otherLane = glm::clamp(state.aiLane + aheadLat, -laneLimit, laneLimit);
            float preferSide = std::abs(farCurvature) > 0.003f
                ? (farCurvature > 0.0f ? -1.0f : 1.0f)
                : (otherLane >= 0.0f ? -1.0f : 1.0f);

            float candidate1 = glm::clamp(otherLane + preferSide * 3.3f, -laneLimit, laneLimit);
            float candidate2 = glm::clamp(otherLane - preferSide * 3.3f, -laneLimit, laneLimit);
            bool c1Blocked = (preferSide < 0.0f) ? sideBlockedLeft : sideBlockedRight;
            bool c2Blocked = (preferSide < 0.0f) ? sideBlockedRight : sideBlockedLeft;
            bool c1Valid = std::abs(candidate1 - otherLane) >= 2.1f && !c1Blocked;
            bool c2Valid = std::abs(candidate2 - otherLane) >= 2.1f && !c2Blocked;

            if (c1Valid || c2Valid) {
                state.overtakeLane = c1Valid ? candidate1 : candidate2;
                state.overtakeTimer = 5.5f;
                state.overtakeTarget = aheadIndex;
                targetLane = state.overtakeLane;
                desiredSpeed = std::min(cornerSpeedLimit, std::max(desiredSpeed, topStraightSpeed + 3.2f * aiPace));
            }
        }

        // Defend: cover the inside of the upcoming corner or the attacker's lane (including vs player in Drive Mode).
        state.defendTimer = std::max(0.0f, state.defendTimer - dt);
        state.defendCooldown = std::max(0.0f, state.defendCooldown - dt);
        if (state.overtakeTimer <= 0.0f) {
            if (state.defendTimer > 0.0f) {
                targetLane = state.defendLane;
            } else if (behindGap > -30.0f && std::abs(behindLat) < 3.4f && behindSpeed > state.speed + 0.8f
                       && state.defendCooldown <= 0.0f && aheadGap > 12.0f) {
                state.defendTimer = 2.6f;
                state.defendCooldown = 6.5f;
                if (std::abs(farCurvature) > 0.003f) {
                    state.defendLane = glm::clamp(farCurvature > 0.0f ? -3.2f : 3.2f, -laneLimit, laneLimit);
                } else {
                    state.defendLane = glm::clamp(state.aiLane + behindLat * 0.85f, -3.6f, 3.6f);
                }
                targetLane = state.defendLane;
            }
        }

        // Respect side-by-side wheel-to-wheel space (especially alongside the player in Drive Mode).
        if (hasSideCar) {
            if (state.aiLane >= sideCarLane) {
                targetLane = std::max(targetLane, glm::clamp(sideCarLane + 2.45f, -laneLimit, laneLimit));
            } else {
                targetLane = std::min(targetLane, glm::clamp(sideCarLane - 2.45f, -laneLimit, laneLimit));
            }
        }

        // Only brake defensively if the passing corridor is blocked or inside a tight corner directly behind a car.
        if (aheadIndex >= 0) {
            float otherLane = glm::clamp(state.aiLane + aheadLat, -laneLimit, laneLimit);
            bool corridorClear = std::abs(targetLane - otherLane) >= 2.1f && std::abs(aheadLat) >= 1.65f;
            bool tightCornerFollow = std::abs(nearCurvature) > 0.024f && aheadGap < 9.5f && std::abs(aheadLat) < 2.0f;
            bool bumperBlocked = aheadGap < 7.2f && std::abs(aheadLat) < 1.65f;
            if ((!corridorClear && bumperBlocked) || tightCornerFollow) {
                desiredSpeed = std::min(desiredSpeed, std::max(aheadSpeed - 1.0f, 6.0f));
            }
        }

        if (carsMoving) {
            if (desiredSpeed > state.speed) {
                float speedRatio = glm::clamp(state.speed / std::max(topStraightSpeed, 1.0f), 0.0f, 1.0f);
                float accel = (AI_ACCEL * grip * aiPace + (slipstreamBoost > 0.4f ? 3.2f : 0.0f))
                            * glm::mix(1.10f, 0.58f, speedRatio);
                state.speed = std::min(desiredSpeed, state.speed + accel * dt);
            } else {
                state.speed = std::max(desiredSpeed, state.speed - brakeDecel * dt);
            }
            float lateralRate = (state.overtakeTimer > 0.0f || hasSideCar)
                ? (5.6f + 0.05f * state.speed)
                : 3.6f;
            float laneError = targetLane - state.aiLane;
            float targetRate = glm::clamp(2.4f * laneError, -lateralRate, lateralRate) * std::sqrt(grip);
            state.laneVelocity += (targetRate - state.laneVelocity) * (1.0f - std::exp(-6.0f * dt));
            state.aiLane = glm::clamp(state.aiLane + state.laneVelocity * dt, -laneLimit, laneLimit);
            state.laneNudge *= std::exp(-2.2f * dt);
            float travelled = state.speed * dt;
            wearTires(state, trackWetness, travelled, std::abs(nearCurvature) * state.speed * state.speed / latGrip);
            state.distance = std::fmod(state.distance + travelled, lapLength);
            state.wheelSpin = std::fmod(state.wheelSpin - travelled / WHEEL_RADIUS, 2.0f * 3.14159265f);
        }

        float effectiveLane = glm::clamp(state.aiLane + state.laneNudge, -5.5f, 5.5f);
        glm::vec3 forwardNow;
        glm::vec3 position = lanePoint(state.distance, effectiveLane, &forwardNow);
        float heading = std::atan2(-forwardNow.z, forwardNow.x);

        const float lookahead = 3.5f * state.scale;
        glm::vec3 aheadForward;
        lanePoint(state.distance + lookahead, effectiveLane, &aheadForward);
        float yawDelta = wrapAngle(std::atan2(-aheadForward.z, aheadForward.x) - heading);
        float pathCurvature = yawDelta / lookahead;

        float steerTarget = glm::clamp(std::atan(wheelbase * state.scale * pathCurvature), -0.45f, 0.45f);
        float rollTarget = glm::clamp(pathCurvature * state.speed * state.speed * 0.00022f, -0.055f, 0.055f);

        float responseDt = carsMoving ? dt : 0.0f;
        state.steerAngle += (steerTarget - state.steerAngle) * (1.0f - std::exp(-11.0f * responseDt));
        state.roll += (rollTarget - state.roll) * (1.0f - std::exp(-7.0f * responseDt));
        state.pitch = 0.0f;

        heading -= std::atan2(state.laneVelocity, std::max(1.0f, state.speed));
        state.yaw = heading;
        state.pose = buildCarPose(position, heading, state.roll, 0.0f);
        updateCarTransforms(state);
    }
}

float nearestSplineDistance(const glm::vec3& position) {
    float bestDistance = 0.0f;
    float bestSquared = std::numeric_limits<float>::max();
    for (size_t i = 0; i < splinePoints.size(); ++i) {
        float dx = splinePoints[i].x - position.x;
        float dz = splinePoints[i].z - position.z;
        float squared = dx * dx + dz * dz;
        if (squared < bestSquared) {
            bestSquared = squared;
            bestDistance = splineArc[i];
        }
    }
    return bestDistance;
}

glm::vec3 resolveStaticCollisions(const CarState& state, glm::vec3& position, const glm::vec3& forward) {
    const float radius = CAR_COLLISION_RADIUS * state.scale;
    glm::vec3 totalNormal(0.0f);

    for (int iter = 0; iter < 2; ++iter) {
        for (float offset : {-1.3f, 0.0f, 1.3f}) {
            glm::vec3 center = position + forward * (offset * state.scale);

            if (center.x < SCENE_MIN.x + radius) {
                float pen = (SCENE_MIN.x + radius) - center.x;
                position.x += pen;
                totalNormal += glm::vec3(1.0f, 0.0f, 0.0f) * pen;
                center.x += pen;
            } else if (center.x > SCENE_MAX.x - radius) {
                float pen = center.x - (SCENE_MAX.x - radius);
                position.x -= pen;
                totalNormal += glm::vec3(-1.0f, 0.0f, 0.0f) * pen;
                center.x -= pen;
            }
            if (center.z < SCENE_MIN.z + radius) {
                float pen = (SCENE_MIN.z + radius) - center.z;
                position.z += pen;
                totalNormal += glm::vec3(0.0f, 0.0f, 1.0f) * pen;
                center.z += pen;
            } else if (center.z > SCENE_MAX.z - radius) {
                float pen = center.z - (SCENE_MAX.z - radius);
                position.z -= pen;
                totalNormal += glm::vec3(0.0f, 0.0f, -1.0f) * pen;
                center.z -= pen;
            }

            for (const Aabb& box : colliders) {
                if (box.min.y > 1.8f || box.max.y < 0.1f) continue;
                float closestX = std::clamp(center.x, box.min.x, box.max.x);
                float closestZ = std::clamp(center.z, box.min.z, box.max.z);
                float dx = center.x - closestX;
                float dz = center.z - closestZ;
                float distSq = dx * dx + dz * dz;
                if (distSq >= radius * radius) continue;

                glm::vec3 normal(0.0f);
                float pen = 0.0f;
                if (distSq > 1e-8f) {
                    float dist = std::sqrt(distSq);
                    normal = glm::vec3(dx / dist, 0.0f, dz / dist);
                    pen = radius - dist;
                } else {
                    float left = center.x - box.min.x;
                    float rightDist = box.max.x - center.x;
                    float back = center.z - box.min.z;
                    float front = box.max.z - center.z;
                    float minSide = std::min(std::min(left, rightDist), std::min(back, front));
                    if (minSide == left) normal = glm::vec3(-1.0f, 0.0f, 0.0f);
                    else if (minSide == rightDist) normal = glm::vec3(1.0f, 0.0f, 0.0f);
                    else if (minSide == back) normal = glm::vec3(0.0f, 0.0f, -1.0f);
                    else normal = glm::vec3(0.0f, 0.0f, 1.0f);
                    pen = radius + minSide;
                }
                position += normal * pen;
                center += normal * pen;
                totalNormal += normal * pen;
            }
        }
    }
    return totalNormal;
}

void resolveCarCollisions(CarState& state, glm::vec3& position, const glm::vec3& forward, float dt) {
    const float selfRadius = 0.95f * state.scale;

    for (CarState& other : cars) {
        if (&other == &state) continue;

        glm::vec3 otherPos(other.pose[3]);
        glm::vec3 otherForward(std::cos(other.yaw), 0.0f, -std::sin(other.yaw));
        glm::vec3 otherRight(std::sin(other.yaw), 0.0f, std::cos(other.yaw));
        float otherRadius = 0.95f * other.scale;
        float combinedRadius = selfRadius + otherRadius;

        float bestPen = 0.0f;
        glm::vec3 bestNormal(0.0f);
        for (float sOff : {-1.3f, 0.0f, 1.3f}) {
            glm::vec3 selfPt = position + forward * (sOff * state.scale);
            for (float oOff : {-1.3f, 0.0f, 1.3f}) {
                glm::vec3 otherPt = otherPos + otherForward * (oOff * other.scale);
                glm::vec3 delta = selfPt - otherPt;
                delta.y = 0.0f;
                float distSq = glm::dot(delta, delta);
                if (distSq < combinedRadius * combinedRadius) {
                    float dist = std::sqrt(std::max(distSq, 1e-8f));
                    float pen = combinedRadius - dist;
                    if (pen > bestPen) {
                        bestPen = pen;
                        bestNormal = distSq > 1e-8f ? delta / dist : glm::normalize(position - otherPos + glm::vec3(0.001f, 0.0f, 0.0f));
                    }
                }
            }
        }

        if (bestPen <= 0.0f) continue;

        position += bestNormal * (bestPen * 0.7f);
        float pushSide = glm::dot(-bestNormal, otherRight);
        other.laneNudge = glm::clamp(other.laneNudge + pushSide * bestPen * 0.45f, -3.5f, 3.5f);

        glm::vec3 otherVel = carsMoving ? (otherForward * other.speed) : glm::vec3(0.0f);
        glm::vec3 relVel = state.velocity - otherVel;
        float relVn = glm::dot(relVel, bestNormal);
        if (relVn < 0.0f) {
            state.velocity -= bestNormal * (relVn * 1.25f);
            state.velocity *= std::exp(-2.0f * dt);
            other.speed = std::max(4.0f, other.speed - std::min(14.0f, -relVn * 0.55f));
            other.laneNudge = glm::clamp(other.laneNudge + pushSide * std::clamp(-relVn * 0.08f, 0.15f, 1.6f), -3.5f, 3.5f);
        }
    }
}

void updateManualCar(CarState& state, float dt) {
    if (!carsMoving) return;

    if (state.pitStopActive) {
        updateCarPitStop(state, dt);
        return;
    }
    state.pitStopCooldown = std::max(0.0f, state.pitStopCooldown - dt);

    glm::vec3 currentPos(state.pose[3]);
    if (isInsidePitBox(currentPos) && std::abs(state.speed) < 7.5f && state.pitStopCooldown <= 0.0f && !pitOccupied(state)) {
        startPitStop(focusedCar, false);
        return;
    }

    float grip = tireGrip(state, trackWetness);
    float maxDriveSpeed = DRIVE_MAX_SPEED * std::sqrt(grip);
    float driveAccel = DRIVE_ACCEL * grip;

    bool wDown = pressedKeys[GLFW_KEY_W];
    bool sDown = pressedKeys[GLFW_KEY_S];
    bool handbrake = pressedKeys[GLFW_KEY_LEFT_SHIFT] || pressedKeys[GLFW_KEY_RIGHT_SHIFT];
    float steerInput = (pressedKeys[GLFW_KEY_A] ? 1.0f : 0.0f) - (pressedKeys[GLFW_KEY_D] ? 1.0f : 0.0f);

    glm::vec3 oldForward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
    glm::vec3 oldRight(std::sin(state.yaw), 0.0f, std::cos(state.yaw));
    float prevForwardSpeed = glm::dot(state.velocity, oldForward);
    float forwardSpeed = prevForwardSpeed;
    float lateralSpeed = glm::dot(state.velocity, oldRight);

    if (wDown && !sDown) {
        forwardSpeed += (forwardSpeed < 0.0f ? DRIVE_BRAKE * grip : driveAccel) * dt;
        state.reverseArmed = false;
        state.reverseHoldTime = 0.0f;
    } else if (sDown && !wDown) {
        if (forwardSpeed > 0.3f) {
            forwardSpeed = std::max(0.0f, forwardSpeed - DRIVE_BRAKE * grip * dt);
            state.reverseArmed = false;
            state.reverseHoldTime = 0.0f;
        } else if (!state.reverseArmed) {
            forwardSpeed = 0.0f;
            state.reverseHoldTime += dt;
            if (state.reverseHoldTime >= REVERSE_ENGAGE_DELAY) {
                state.reverseArmed = true;
            }
        } else {
            forwardSpeed -= DRIVE_REVERSE_ACCEL * grip * dt;
        }
    } else {
        float drag = DRIVE_DRAG * dt;
        forwardSpeed = std::abs(forwardSpeed) <= drag ? 0.0f : forwardSpeed - std::copysign(drag, forwardSpeed);
        if (std::abs(forwardSpeed) <= 0.3f) {
            state.reverseArmed = true;
            state.reverseHoldTime = 0.0f;
        } else {
            state.reverseArmed = false;
            state.reverseHoldTime = 0.0f;
        }
    }

    if (handbrake) {
        float hbDrag = DRIVE_HANDBRAKE_DRAG * grip * dt;
        forwardSpeed = std::abs(forwardSpeed) <= hbDrag ? 0.0f : forwardSpeed - std::copysign(hbDrag, forwardSpeed);
    }

    // Retain momentum when rain or wear lowers the attainable speed.
    float speedLimit = std::max(maxDriveSpeed, prevForwardSpeed - DRIVE_DRAG * dt);
    forwardSpeed = std::clamp(forwardSpeed, -DRIVE_REVERSE_SPEED, speedLimit);
    state.velocity = oldForward * forwardSpeed + oldRight * lateralSpeed;

    float speedMag = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
    float maxSteer = 0.52f / (1.0f + 0.035f * speedMag);
    state.steerAngle += (steerInput * maxSteer - state.steerAngle) * (1.0f - std::exp(-9.0f * dt));

    float wheelbase = std::max(0.1f, std::abs(coords.wheelCenters[0].x - coords.wheelCenters[2].x));
    float yawRate = (forwardSpeed / wheelbase) * std::tan(state.steerAngle);
    // Limit body rotation at speed while letting slicks on standing water wash wide.
    float maxYawRate = 36.0f * std::sqrt(grip) / std::max(1.0f, std::abs(forwardSpeed));
    yawRate = glm::clamp(yawRate, -maxYawRate, maxYawRate);
    if (handbrake && forwardSpeed > 2.0f) {
        yawRate *= 1.45f;
    }
    state.yaw += yawRate * dt;

    glm::vec3 forward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
    glm::vec3 right(std::sin(state.yaw), 0.0f, std::cos(state.yaw));
    forwardSpeed = glm::dot(state.velocity, forward);
    lateralSpeed = glm::dot(state.velocity, right);

    float lateralResponse = (handbrake ? 2.0f : 30.0f) * grip;
    float lateralLimit = (handbrake ? 9.0f : 42.0f) * grip * dt;
    float correction = lateralSpeed * (1.0f - std::exp(-lateralResponse * dt));
    lateralSpeed -= glm::clamp(correction, -lateralLimit, lateralLimit);
    if (std::abs(lateralSpeed) > 2.0f) {
        float scrub = 0.18f * std::abs(lateralSpeed) * dt;
        forwardSpeed = std::abs(forwardSpeed) <= scrub ? 0.0f : forwardSpeed - std::copysign(scrub, forwardSpeed);
    }

    state.velocity = forward * forwardSpeed + right * lateralSpeed;
    state.speed = forwardSpeed;

    float longAccel = (forwardSpeed - prevForwardSpeed) / dt;
    float rollTarget = glm::clamp(yawRate * forwardSpeed * 0.00065f, -0.055f, 0.055f);
    float pitchTarget = glm::clamp(longAccel * 0.0018f, -0.045f, 0.045f);
    state.roll += (rollTarget - state.roll) * (1.0f - std::exp(-6.0f * dt));
    state.pitch += (pitchTarget - state.pitch) * (1.0f - std::exp(-8.0f * dt));

    glm::vec3 position(state.pose[3]);
    glm::vec3 target = position + state.velocity * dt;

    resolveCarCollisions(state, target, forward, dt);
    glm::vec3 wallNormal = resolveStaticCollisions(state, target, forward);
    if (glm::length(wallNormal) > 1e-5f) {
        glm::vec3 n = glm::normalize(wallNormal);
        float vn = glm::dot(state.velocity, n);
        if (vn < 0.0f) {
            float restitution = (-vn > 10.0f) ? 0.22f : 0.0f;
            state.velocity -= n * ((1.0f + restitution) * vn);
            float scrapeScale = std::max(0.85f, 1.0f - (-vn) * 0.01f) * std::exp(-1.5f * dt);
            state.velocity *= scrapeScale;
        }
    }

    state.speed = glm::dot(state.velocity, forward);
    wearTires(state, trackWetness, glm::length(target - position),
              std::abs(yawRate * forwardSpeed) / 36.0f + std::abs(lateralSpeed) / 6.0f);
    float travelled = glm::dot(target - position, forward);
    state.wheelSpin = std::fmod(state.wheelSpin - travelled / WHEEL_RADIUS, 2.0f * 3.14159265f);

    state.pose = buildCarPose(target, state.yaw, state.roll, state.pitch);
    updateCarTransforms(state);
}

void enterDriveMode() {
    driveMode = true;
    chaseCamera = true;
    cameraTour = false;

    CarState& state = cars[focusedCar];
    state.pitRoute = PitRoute::Racing;
    state.manual = true;
    state.yaw = std::atan2(-state.pose[0][2], state.pose[0][0]);
    glm::vec3 forward(std::cos(state.yaw), 0.0f, -std::sin(state.yaw));
    state.velocity = forward * state.speed;
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.reverseHoldTime = 0.0f;
    state.reverseArmed = false;
    syncCarRenderState(state);
    snapChaseCamera();
}

void exitDriveMode() {
    CarState& state = cars[focusedCar];
    state.manual = false;
    state.pitStopActive = false;
    state.pitStopTimer = 0.0f;
    state.speed = std::max(0.0f, state.speed);
    state.laneVelocity = 0.0f;
    state.laneNudge = 0.0f;
    state.velocity = glm::vec3(0.0f);
    state.distance = nearestSplineDistance(state.pose[3]);
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.reverseHoldTime = 0.0f;
    state.reverseArmed = false;
    syncCarRenderState(state);
    driveMode = false;
    chaseCamera = false;
}

void resetFocusedCar() {
    CarState& state = cars[focusedCar];
    state.pitRoute = PitRoute::Racing;
    state.pitStopActive = false;
    state.pitStopTimer = 0.0f;
    float distance = nearestSplineDistance(state.pose[3]);
    float lane = state.manual ? 0.0f : state.laneOffset;

    glm::vec3 forward;
    glm::vec3 position = lanePoint(distance, lane, &forward);
    state.distance = distance;
    state.yaw = std::atan2(-forward.z, forward.x);
    state.speed = state.manual ? 0.0f : state.cruiseSpeed;
    state.laneNudge = 0.0f;
    state.aiLane = lane;
    state.laneVelocity = 0.0f;
    state.overtakeTimer = 0.0f;
    state.overtakeTarget = -1;
    state.defendTimer = 0.0f;
    state.defendCooldown = 0.0f;
    state.velocity = glm::vec3(0.0f);
    state.steerAngle = 0.0f;
    state.roll = 0.0f;
    state.pitch = 0.0f;
    state.reverseHoldTime = 0.0f;
    state.reverseArmed = false;
    state.pose = buildCarPose(position, state.yaw, 0.0f, 0.0f);
    syncCarRenderState(state);
    if (chaseCamera) snapChaseCamera();
}

std::unique_ptr<SceneAsset> loadModel(const std::string& name) {
    auto asset = std::make_unique<SceneAsset>();
    asset->name = name;
    try {
        asset->model.LoadModel("models/f1_circuit/" + name + ".obj");
    } catch (const std::exception& e) {
        std::cerr << "Failed to load model " << name << ": " << e.what() << std::endl;
        throw;
    }
    return asset;
}

void addAsset(const std::string& name) {
    sceneAssets.push_back(loadModel(name));
}

// Instance transforms for pine_tree.obj, filtered against the scene colliders.
std::vector<glm::mat4> loadPineInstances() {
    std::vector<glm::mat4> transforms;
    std::ifstream file("models/f1_circuit/pine_instances.json");
    if (!file) {
        std::cout << "pine_instances.json not found, no trees instanced" << std::endl;
        return transforms;
    }

    try {
        json j;
        file >> j;
        for (const auto& point : j.at("instances")) {
            glm::vec3 position(point.at(0).get<float>(), 0.0f, point.at(1).get<float>());
            bool blocked = false;
            for (const Aabb& box : colliders) {
                if (position.x > box.min.x - 3.0f && position.x < box.max.x + 3.0f &&
                    position.z > box.min.z - 3.0f && position.z < box.max.z + 3.0f) {
                    blocked = true;
                    break;
                }
            }
            if (!blocked) {
                for (const glm::vec3& sp : splinePoints) {
                    float dx = position.x - sp.x;
                    float dz = position.z - sp.z;
                    if (dx * dx + dz * dz < 13.0f * 13.0f) {
                        blocked = true;
                        break;
                    }
                }
            }
            if (!blocked) transforms.push_back(glm::translate(glm::mat4(1.0f), position));
        }
    } catch (const json::exception& e) {
        std::cerr << "Pine instance parse error: " << e.what() << std::endl;
    }
    return transforms;
}

void initCars() {
    for (int i = 0; i < CAR_COUNT; ++i) {
        CarState& state = cars[i];
        state.speed = CAR_SETUPS[i].speed;
        state.cruiseSpeed = CAR_SETUPS[i].speed;
        state.laneOffset = CAR_SETUPS[i].laneOffset;
        state.aiLane = CAR_SETUPS[i].laneOffset;
        state.distance = CAR_SETUPS[i].gridOffset;
        state.accentColor = CAR_SETUPS[i].accentColor;
        state.accentMix = CAR_SETUPS[i].accentMix;
        state.liveryIndex = CAR_SETUPS[i].liveryIndex;
        state.tireCompound = CAR_SETUPS[i].tireCompound;
        state.nextTireCompound = (state.tireCompound + 1) % (int)TIRE_COMPOUNDS.size();
    }
}

void initModels() {
    loadSceneCoords();
    buildPath();

    addAsset("ground");
    addAsset("track");
    addAsset("curbs");
    addAsset("barriers");
    addAsset("pit_building");
    addAsset("grandstand");
    addAsset("start_bridge");
    addAsset("light_poles");
    crowdAsset = loadModel("crowd");
    billboardsAsset = loadModel("billboards");
    treesAsset = loadModel("trees");
    containersAsset = loadModel("containers");
    towerAsset = loadModel("tower");
    pitBoxAsset = loadModel("pit_box");
    pitMechanicAsset = loadModel("pit_mechanic");
    pineTreeAsset = loadModel("pine_tree");
    pineInstances = loadPineInstances();
    pineTreeAsset->model.SetupInstances(pineInstances);

    carBodies[0] = loadModel("car_body");
    carBodies[1] = loadModel("car_body_2");
    carBodies[2] = loadModel("car_body_3");
    const char* wheelNames[4] = {"wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr"};
    for (int i = 0; i < 4; ++i) {
        carWheels[i] = loadModel(wheelNames[i]);
    }

    initCars();
    updateCars(0.0f);
    for (CarState& state : cars) {
        syncCarRenderState(state);
    }
}

void initTrackLights() {
    trackLights.clear();
    if (lapLength <= 0.0f) return;
    for (int i = 0; i < TRACK_LIGHT_COUNT; ++i) {
        float d = lapLength * ((float)i + 0.5f) / TRACK_LIGHT_COUNT;
        glm::vec3 tangent;
        glm::vec3 p = samplePath(d, tangent);
        glm::vec3 side = glm::normalize(glm::cross(tangent, glm::vec3(0.0f, 1.0f, 0.0f)));
        if (i % 2 == 1) side = -side;
        PointLight light;
        light.position = p + side * 8.0f + glm::vec3(0.0f, 3.0f, 0.0f);
        light.color = glm::vec3(1.0f, 0.72f, 0.42f) * 0.45f;
        light.radius = 16.0f;
        trackLights.push_back(light);
    }
}

void initLighting() {
    initTrackLights();

    glGenBuffers(1, &lightPosSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, lightPosSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, (MAX_POINT_LIGHTS + TRACK_LIGHT_COUNT + 2) * sizeof(glm::vec4), nullptr, GL_DYNAMIC_DRAW);
    glGenBuffers(1, &lightColorSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, lightColorSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, (MAX_POINT_LIGHTS + TRACK_LIGHT_COUNT + 2) * sizeof(glm::vec4), nullptr, GL_DYNAMIC_DRAW);
    glGenBuffers(1, &tileCountSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, tileCountSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, tileCounts.size() * sizeof(int), nullptr, GL_DYNAMIC_DRAW);
    glGenBuffers(1, &tileIndexSSBO);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, tileIndexSSBO);
    glBufferData(GL_SHADER_STORAGE_BUFFER, tileIndices.size() * sizeof(int), nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, lightPosSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, lightColorSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, tileCountSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, tileIndexSSBO);
}

glm::vec3 currentPitSignalColor() {
    float t = (float)glfwGetTime();
    for (const CarState& state : cars) {
        if (state.pitStopActive) {
            float pulse = 0.55f + 0.45f * std::sin(t * 14.0f);
            return glm::vec3(4.2f, 1.35f, 0.08f) * pulse;
        }
    }
    const CarState& focus = cars[focusedCar];
    if (focus.pitStopCooldown > 3.2f) {
        float flash = 0.6f + 0.4f * std::sin(t * 18.0f);
        return glm::vec3(0.15f, 4.5f, 0.55f) * flash;
    }
    if (isInsidePitLane(glm::vec3(focus.renderPose[3]))) {
        float pulse = 0.7f + 0.3f * std::sin(t * 8.0f);
        return glm::vec3(0.20f, 3.6f, 1.10f) * pulse;
    }
    return glm::vec3(0.18f, 2.6f, 0.48f);
}

void computePitMechanicTransforms(std::array<glm::mat4, 4>& outTransforms) {
    int servicingCar = -1;
    for (int i = 0; i < CAR_COUNT; ++i) {
        if (cars[i].pitStopActive) {
            servicingCar = i;
            break;
        }
    }

    float t = (float)glfwGetTime();
    float p = servicingCar >= 0
        ? glm::clamp(cars[servicingCar].pitStopTimer / PIT_STOP_DURATION, 0.0f, 1.0f)
        : 0.0f;
    float approach = servicingCar >= 0
        ? glm::smoothstep(0.0f, 0.22f, p) * (1.0f - glm::smoothstep(0.76f, 0.98f, p))
        : 0.0f;
    float work = servicingCar >= 0
        ? glm::smoothstep(0.20f, 0.28f, p) * (1.0f - glm::smoothstep(0.70f, 0.78f, p))
        : 0.0f;

    glm::vec3 boxCenter = servicingCar >= 0 ? glm::vec3(cars[servicingCar].renderPose[3]) : PIT_BOX_CENTER;
    boxCenter.y = 0.0f;

    for (int i = 0; i < 4; ++i) {
        float sideSign = (i % 2 == 0) ? -1.0f : 1.0f;
        float axleX = (i < 2) ? 1.50f : -1.50f;
        glm::vec3 standbyPos(PIT_BOX_CENTER.x + axleX, 0.0f, PIT_BOX_CENTER.z + sideSign * 2.35f);
        glm::vec3 workPos(boxCenter.x + axleX, 0.0f, boxCenter.z + sideSign * 1.48f);

        float gunJitter = work * 0.04f * std::sin(t * 34.0f + i * 1.7f);
        glm::vec3 pos = glm::mix(standbyPos, workPos, approach);
        pos.z -= sideSign * gunJitter;
        pos.y = -0.12f * work + (1.0f - approach) * 0.01f * std::sin(t * 2.5f + i);

        // Model faces +Z in local space: sideSign < 0 (Z < center) faces +Z (0 rad), sideSign > 0 faces -Z (PI rad)
        float yaw = (sideSign < 0.0f) ? 0.0f : 3.14159265f;
        float leanPitch = 0.24f * work;

        glm::mat4 m = glm::translate(glm::mat4(1.0f), pos)
                    * glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f))
                    * glm::rotate(glm::mat4(1.0f), leanPitch, glm::vec3(1.0f, 0.0f, 0.0f));
        outTransforms[i] = m;
    }
}

// shortcut: tile lists are built on the CPU each frame; upgrade to a compute build
// if light count or CPU cost outgrows the tiny per-frame budget.
void updateLighting(const glm::mat4& vp, const glm::mat4& viewMatrix) {
    lightPosRadius.clear();
    lightColorIntensity.clear();

    glm::vec3 floodColor = floodlightsEnabled ? glm::vec3(1.0f, 0.82f, 0.58f) * 1.35f : glm::vec3(0.0f);
    for (int i = 0; i < MAX_POINT_LIGHTS; ++i) {
        lightPosRadius.emplace_back(coords.lightHeads[i], 90.0f);
        lightColorIntensity.emplace_back(floodColor, 1.0f);
    }
    if (trackLightsEnabled) {
        for (const PointLight& light : trackLights) {
            lightPosRadius.emplace_back(light.position, light.radius);
            lightColorIntensity.emplace_back(light.color, 1.0f);
        }
    }
    glm::vec3 pitBeacon = currentPitSignalColor() * 0.42f;
    lightPosRadius.emplace_back(glm::vec3(PIT_BOX_CENTER.x, 3.9f, PIT_BOX_CENTER.z), 20.0f);
    lightColorIntensity.emplace_back(pitBeacon, 1.0f);

    std::fill(tileCounts.begin(), tileCounts.end(), 0);

    const float tileW = (float)fbWidth / LIGHT_TILE_X;
    const float tileH = (float)fbHeight / LIGHT_TILE_Y;
    for (int li = 0; li < (int)lightPosRadius.size(); ++li) {
        glm::vec3 viewPos = glm::vec3(viewMatrix * glm::vec4(glm::vec3(lightPosRadius[li]), 1.0f));
        float depth = -viewPos.z;
        float radius = lightPosRadius[li].w;
        if (depth + radius < 0.1f) continue;

        int x0 = 0, x1 = LIGHT_TILE_X - 1, y0 = 0, y1 = LIGHT_TILE_Y - 1;
        if (depth - radius > 0.1f) {
            glm::vec4 clip = renderProjection * glm::vec4(viewPos, 1.0f);
            glm::vec2 ndc = glm::vec2(clip) / clip.w;
            glm::vec2 px = (ndc * 0.5f + 0.5f) * glm::vec2((float)fbWidth, (float)fbHeight);
            float rpx = radius * renderProjection[1][1] / depth * (fbHeight * 0.5f);
            x0 = std::max(0, (int)std::floor((px.x - rpx) / tileW));
            x1 = std::min(LIGHT_TILE_X - 1, (int)std::floor((px.x + rpx) / tileW));
            y0 = std::max(0, (int)std::floor((px.y - rpx) / tileH));
            y1 = std::min(LIGHT_TILE_Y - 1, (int)std::floor((px.y + rpx) / tileH));
            if (x0 > x1 || y0 > y1) continue;
        }
        for (int ty = y0; ty <= y1; ++ty) {
            for (int tx = x0; tx <= x1; ++tx) {
                int t = ty * LIGHT_TILE_X + tx;
                if (tileCounts[t] < MAX_TILE_LIGHTS) {
                    tileIndices[t * MAX_TILE_LIGHTS + tileCounts[t]++] = li;
                }
            }
        }
    }

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, lightPosSSBO);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, lightPosRadius.size() * sizeof(glm::vec4), lightPosRadius.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, lightColorSSBO);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, lightColorIntensity.size() * sizeof(glm::vec4), lightColorIntensity.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, tileCountSSBO);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, tileCounts.size() * sizeof(int), tileCounts.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, tileIndexSSBO);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, tileIndices.size() * sizeof(int), tileIndices.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

void initPineCulling() {
    if (!pineTreeAsset || pineInstances.empty()) return;
    pineAllInstanceVBO = pineTreeAsset->model.GetInstanceBuffer();
    pineCullCount = (GLsizei)pineInstances.size();

    glGenBuffers(1, &pineVisibleVBO);
    glBindBuffer(GL_ARRAY_BUFFER, pineVisibleVBO);
    glBufferData(GL_ARRAY_BUFFER, pineCullCount * sizeof(glm::mat4), nullptr, GL_DYNAMIC_COPY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    GLuint args[5] = {(GLuint)pineTreeAsset->model.GetIndexCount(), 0, 0, 0, 0};
    glGenBuffers(1, &pineDrawArgs);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, pineDrawArgs);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(args), args, GL_DYNAMIC_COPY);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);

    cullShader.loadComputeShader("shaders/cull.comp");
    cullViewProjectionLoc = glGetUniformLocation(cullShader.shaderProgram, "viewProjection");
    cullInstanceCountLoc = glGetUniformLocation(cullShader.shaderProgram, "instanceCount");
    cullSphereCenterLoc = glGetUniformLocation(cullShader.shaderProgram, "sphereCenter");
    cullSphereRadiusLoc = glGetUniformLocation(cullShader.shaderProgram, "sphereRadius");
}

// shortcut: frustum culling only; add Hi-Z/occlusion queries if overdraw behind hills matters.
void cullPines(const glm::mat4& vp) {
    if (!pineVisibleVBO || pineCullCount == 0) return;

    GLuint zero = 0;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, pineDrawArgs);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 4, sizeof(GLuint), &zero);

    cullShader.useShaderProgram();
    glUniformMatrix4fv(cullViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(vp));
    glUniform1i(cullInstanceCountLoc, pineCullCount);
    glUniform3f(cullSphereCenterLoc, 0.0f, 4.8f, 0.0f);
    glUniform1f(cullSphereRadiusLoc, 5.2f);

    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, pineAllInstanceVBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, pineVisibleVBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, pineDrawArgs);
    glDispatchCompute((pineCullCount + 63) / 64, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT | GL_COMMAND_BARRIER_BIT);
}

glm::vec3 currentLightDirection() {
    return dayFactor > 0.05f ? glm::normalize(-sunDirection) : moonDirection;
}

glm::vec3 currentFogColor() {
    return glm::mix(fogColor, glm::vec3(0.42f, 0.52f, 0.68f), dayFactor * 0.75f);
}

void updateSky(float dt) {
    if (skyAnimated) {
        skyTime = std::fmod(skyTime + dt * skyTimeScale, 24.0f);
        if (skyTime < 0.0f) skyTime += 24.0f;
    }
    cloudTime += dt * 0.01f;

    const float twoPi = 2.0f * 3.14159265f;
    float angle = (skyTime - 6.0f) / 24.0f * twoPi;
    float elevation = std::sin(angle);
    float horizontal = std::cos(angle);
    float azimuth = angle + 0.6f;
    sunDirection = glm::normalize(glm::vec3(std::cos(azimuth) * horizontal, elevation,
                                            std::sin(azimuth) * horizontal));
    moonDirToSky = glm::normalize(-sunDirection + glm::vec3(-0.16f, 0.0f, -0.30f));
    moonDirection = -moonDirToSky;
    dayFactor = glm::smoothstep(-0.08f, 0.22f, sunDirection.y);
}

void updateLightSpaceMatrix() {
    const glm::vec3 circuitMin(-230.0f, 0.0f, -150.0f);
    const glm::vec3 circuitMax(240.0f, 40.0f, 90.0f);
    const glm::vec3 center = (circuitMin + circuitMax) * 0.5f;
    glm::vec3 lightDirection = currentLightDirection();
    glm::vec3 up = std::abs(glm::dot(lightDirection, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.98f
        ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    glm::mat4 lightView = glm::lookAt(center - lightDirection * 300.0f, center, up);

    glm::vec3 lightMin(std::numeric_limits<float>::max());
    glm::vec3 lightMax(-std::numeric_limits<float>::max());
    for (int i = 0; i < 8; ++i) {
        glm::vec3 corner((i & 1) ? circuitMax.x : circuitMin.x,
                         (i & 2) ? circuitMax.y : circuitMin.y,
                         (i & 4) ? circuitMax.z : circuitMin.z);
        glm::vec3 lightCorner = glm::vec3(lightView * glm::vec4(corner, 1.0f));
        lightMin = glm::min(lightMin, lightCorner);
        lightMax = glm::max(lightMax, lightCorner);
    }

    lightSpaceMatrix = glm::ortho(lightMin.x - 2.0f, lightMax.x + 2.0f,
                                  lightMin.y - 2.0f, lightMax.y + 2.0f,
                                  -lightMax.z - 2.0f, -lightMin.z + 2.0f) * lightView;
}

bool checkFramebufferComplete(const char* label) {
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status == GL_FRAMEBUFFER_COMPLETE) return true;

    const char* reason = "UNKNOWN";
    switch (status) {
        case GL_FRAMEBUFFER_UNDEFINED:                     reason = "GL_FRAMEBUFFER_UNDEFINED"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:         reason = "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT: reason = "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:        reason = "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:        reason = "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER"; break;
        case GL_FRAMEBUFFER_UNSUPPORTED:                   reason = "GL_FRAMEBUFFER_UNSUPPORTED"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:        reason = "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:      reason = "GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS"; break;
    }
    std::cerr << "Framebuffer [" << label << "] incomplete: " << reason
              << " (0x" << std::hex << status << std::dec << ")" << std::endl;
    return false;
}

void initShadowResources() {
    glGenFramebuffers(1, &shadowFBO);
    glGenTextures(1, &shadowMap);

    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_SIZE, SHADOW_SIZE, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float borderColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowMap, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    checkFramebufferComplete("shadowFBO");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    updateLightSpaceMatrix();

    depthShader.useShaderProgram();
    depthLightSpaceLoc = glGetUniformLocation(depthShader.shaderProgram, "lightSpaceMatrix");
    depthModelLoc = glGetUniformLocation(depthShader.shaderProgram, "model");
    depthUseInstancingLoc = glGetUniformLocation(depthShader.shaderProgram, "useInstancing");
    glUniform1i(depthUseInstancingLoc, 0);
}

void initRain() {
    glm::vec3 cam = myCamera.getPosition();
    rainDrops.resize(RAIN_COUNT);
    rainSpeeds.resize(RAIN_COUNT);
    rainVertices.resize(RAIN_COUNT * 6);

    for (int i = 0; i < RAIN_COUNT; ++i) {
        rainDrops[i] = glm::vec3(cam.x + (random01(rng) * 2.0f - 1.0f) * 55.0f,
                                 5.0f + random01(rng) * 55.0f,
                                 cam.z + (random01(rng) * 2.0f - 1.0f) * 55.0f);
        rainSpeeds[i] = 45.0f + random01(rng) * 20.0f;
    }

    glGenVertexArrays(1, &rainVAO);
    glGenBuffers(1, &rainVBO);
    glBindVertexArray(rainVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainVBO);
    glBufferData(GL_ARRAY_BUFFER, rainVertices.size() * sizeof(float), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    rainParticles.assign(MAX_RAIN_PARTICLES, RainParticle{});
    glGenVertexArrays(1, &rainParticleVAO);
    glGenBuffers(1, &rainParticleVBO);
    glBindVertexArray(rainParticleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainParticleVBO);
    glBufferData(GL_ARRAY_BUFFER, MAX_RAIN_PARTICLES * 6 * sizeof(float), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(4 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(5 * sizeof(float)));
    glBindVertexArray(0);
}

void spawnRainParticle(const glm::vec3& position, const glm::vec3& velocity,
                       float life, float size, float kind) {
    if (rainParticles.empty()) return;
    RainParticle& particle = rainParticles[rainParticleCursor];
    rainParticleCursor = (rainParticleCursor + 1) % (int)rainParticles.size();
    particle.position = position;
    particle.velocity = velocity;
    particle.life = life;
    particle.maxLife = life;
    particle.size = size;
    particle.kind = kind;
}

void updateRainParticles(float dt) {
    float wetTarget = rainEnabled ? 1.0f : 0.0f;
    float waterRate = rainEnabled ? 0.028f : 0.015f;
    trackWetness += (wetTarget - trackWetness) * (1.0f - std::exp(-waterRate * dt));

    for (RainParticle& particle : rainParticles) {
        if (particle.life <= 0.0f) continue;
        particle.life -= dt;
        if (particle.life <= 0.0f) continue;
        particle.velocity.y -= 9.81f * dt;
        particle.velocity *= std::exp(-1.2f * dt);
        particle.position += particle.velocity * dt;
        if (particle.position.y < 0.02f) {
            particle.position.y = 0.02f;
            particle.velocity.y = std::abs(particle.velocity.y) * 0.15f;
            particle.velocity.x *= 0.7f;
            particle.velocity.z *= 0.7f;
        }
    }

    if (!rainEnabled || !carsMoving) {
        sprayAccumulator.fill(0.0f);
        return;
    }

    for (int c = 0; c < CAR_COUNT; ++c) {
        CarState& state = cars[c];
        float speed = std::abs(state.speed);
        if (speed < 8.3f) {
            sprayAccumulator[c] = 0.0f;
            continue;
        }
        sprayAccumulator[c] += dt * (speed - 8.0f) * 1.5f;
        int guard = 0;
        while (sprayAccumulator[c] >= 1.0f && guard++ < 8) {
            sprayAccumulator[c] -= 1.0f;
            int wheel = random01(rng) < 0.5f ? 2 : 3;
            glm::vec3 wheelPosition(state.wheelTransforms[wheel][3]);
            glm::vec3 forwardVec = glm::normalize(glm::vec3(state.renderPose[0][0], 0.0f, state.renderPose[0][2]));
            glm::vec3 rightVec = glm::normalize(glm::vec3(state.renderPose[2][0], 0.0f, state.renderPose[2][2]));
            float side = (wheel == 2) ? -1.0f : 1.0f;
            glm::vec3 velocity = -forwardVec * (2.0f + speed * 0.12f)
                               + rightVec * side * (0.5f + random01(rng) * 1.6f)
                               + glm::vec3(0.0f, 1.4f + random01(rng) * 1.6f, 0.0f);
            spawnRainParticle(wheelPosition + glm::vec3(0.0f, 0.15f, 0.0f) + rightVec * (side * 0.18f),
                              velocity, 0.45f + random01(rng) * 0.35f,
                              0.35f + random01(rng) * 0.4f, 1.0f);
        }
    }
}

void initSkybox() {
    const float vertices[] = {
        -1, -1, -1,  1, -1, -1,  1,  1, -1,  1,  1, -1, -1,  1, -1, -1, -1, -1,
        -1, -1,  1,  1, -1,  1,  1,  1,  1,  1,  1,  1, -1,  1,  1, -1, -1,  1,
        -1,  1,  1,  1,  1,  1,  1,  1, -1,  1,  1, -1, -1,  1, -1, -1,  1,  1,
        -1, -1, -1,  1, -1, -1,  1, -1,  1,  1, -1,  1, -1, -1,  1, -1, -1, -1,
        -1, -1, -1, -1,  1, -1, -1,  1,  1, -1,  1,  1, -1, -1,  1, -1, -1, -1,
         1, -1, -1,  1,  1, -1,  1,  1,  1,  1,  1,  1,  1, -1,  1,  1, -1, -1
    };

    glGenVertexArrays(1, &skyboxVAO);
    glGenBuffers(1, &skyboxVBO);
    glBindVertexArray(skyboxVAO);
    glBindBuffer(GL_ARRAY_BUFFER, skyboxVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    skyboxShader.useShaderProgram();
    skyboxProjectionLoc = glGetUniformLocation(skyboxShader.shaderProgram, "projection");
    skyboxViewLoc = glGetUniformLocation(skyboxShader.shaderProgram, "view");
    skySunDirLoc = glGetUniformLocation(skyboxShader.shaderProgram, "sunDir");
    skyMoonDirLoc = glGetUniformLocation(skyboxShader.shaderProgram, "moonDir");
    skyHorizonLoc = glGetUniformLocation(skyboxShader.shaderProgram, "horizonColor");
    skyMoonColorLoc = glGetUniformLocation(skyboxShader.shaderProgram, "moonColor");
    skyTimeLoc = glGetUniformLocation(skyboxShader.shaderProgram, "time");
    skyCloudTimeLoc = glGetUniformLocation(skyboxShader.shaderProgram, "cloudTime");
    skyStarRotationLoc = glGetUniformLocation(skyboxShader.shaderProgram, "starRotation");
    skyPollutionLoc = glGetUniformLocation(skyboxShader.shaderProgram, "lightPollution");
}

void drawFullscreenQuad() {
    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

void destroyPostProcessFBOs() {
    if (hdrFBO) { glDeleteFramebuffers(1, &hdrFBO); hdrFBO = 0; }
    if (hdrColorTex) { glDeleteTextures(1, &hdrColorTex); hdrColorTex = 0; }
    if (hdrBrightTex) { glDeleteTextures(1, &hdrBrightTex); hdrBrightTex = 0; }
    if (hdrDepthTex) { glDeleteTextures(1, &hdrDepthTex); hdrDepthTex = 0; }
    if (ssrFBO) { glDeleteFramebuffers(1, &ssrFBO); ssrFBO = 0; }
    if (ssrTex) { glDeleteTextures(1, &ssrTex); ssrTex = 0; }
    if (volFBO) { glDeleteFramebuffers(1, &volFBO); volFBO = 0; }
    if (volTex) { glDeleteTextures(1, &volTex); volTex = 0; }
    for (int i = 0; i < 2; ++i) {
        if (taaFBO[i]) { glDeleteFramebuffers(1, &taaFBO[i]); taaFBO[i] = 0; }
        if (taaTex[i]) { glDeleteTextures(1, &taaTex[i]); taaTex[i] = 0; }
        if (blurFBO[i]) { glDeleteFramebuffers(1, &blurFBO[i]); blurFBO[i] = 0; }
        if (blurTex[i]) { glDeleteTextures(1, &blurTex[i]); blurTex[i] = 0; }
    }
}

// shortcut: HDR targets are single-sample (no MSAA); TAA hides most edge aliasing.
void createPostProcessFBOs(int width, int height) {
    destroyPostProcessFBOs();

    auto makeColorTarget = [](GLuint& fbo, GLuint& tex, int w, int h, const char* label) {
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        checkFramebufferComplete(label);
    };

    glGenFramebuffers(1, &hdrFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, hdrFBO);

    glGenTextures(1, &hdrColorTex);
    glBindTexture(GL_TEXTURE_2D, hdrColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdrColorTex, 0);

    glGenTextures(1, &hdrBrightTex);
    glBindTexture(GL_TEXTURE_2D, hdrBrightTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, hdrBrightTex, 0);

    glGenTextures(1, &hdrDepthTex);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, hdrDepthTex, 0);

    const GLenum hdrAttachments[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, hdrAttachments);
    checkFramebufferComplete("hdrFBO");

    makeColorTarget(ssrFBO, ssrTex, width, height, "ssrFBO");
    for (int i = 0; i < 2; ++i) {
        makeColorTarget(taaFBO[i], taaTex[i], width, height, i == 0 ? "taaFBO[0]" : "taaFBO[1]");
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    volWidth = std::max(1, width / 2);
    volHeight = std::max(1, height / 2);
    makeColorTarget(volFBO, volTex, volWidth, volHeight, "volFBO");

    for (int i = 0; i < 2; ++i) {
        makeColorTarget(blurFBO[i], blurTex[i], width, height, i == 0 ? "blurFBO[0]" : "blurFBO[1]");
    }

    taaWrite = 0;
    taaRead = 0;
    taaFirstFrame = true;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void initPostProcessQuad() {
    const float vertices[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f
    };
    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);
    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
}

void postProcess() {
    glDisable(GL_DEPTH_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glm::mat4 currentVP = view * renderProjection;
    glm::mat4 invVP = glm::inverse(currentVP);

    // Screen-space reflections on the wet surface.
    glBindFramebuffer(GL_FRAMEBUFFER, ssrFBO);
    glViewport(0, 0, fbWidth, fbHeight);
    ssrShader.useShaderProgram();
    glUniformMatrix4fv(ssrViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(currentVP));
    glUniformMatrix4fv(ssrInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
    glUniformMatrix4fv(ssrViewLoc, 1, GL_FALSE, glm::value_ptr(view));
    glUniform3fv(ssrSkyColorLoc, 1, glm::value_ptr(currentFogColor()));
    glUniform3fv(ssrCameraPosLoc, 1, glm::value_ptr(myCamera.getPosition()));
    glUniform1f(ssrWetnessLoc, ssrEnabled ? glm::mix(0.35f, 1.0f, trackWetness) : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hdrColorTex);
    glUniform1i(ssrSceneLoc, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(ssrDepthLoc, 1);
    drawFullscreenQuad();

    // Temporal accumulation with reprojection and neighbourhood clamp.
    int write = taaWrite;
    glBindFramebuffer(GL_FRAMEBUFFER, taaFBO[write]);
    glViewport(0, 0, fbWidth, fbHeight);
    taaShader.useShaderProgram();
    glUniformMatrix4fv(taaInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
    glUniformMatrix4fv(taaPrevViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(prevViewProjection));
    glUniform1f(taaBlendLoc, (taaEnabled && !taaFirstFrame) ? 0.9f : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, ssrTex);
    glUniform1i(taaCurrentLoc, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, taaTex[1 - write]);
    glUniform1i(taaHistoryLoc, 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(taaDepthLoc, 2);
    drawFullscreenQuad();
    taaRead = write;
    taaWrite = 1 - write;
    taaFirstFrame = false;

    // Half-resolution light shafts from the shadow map.
    glBindFramebuffer(GL_FRAMEBUFFER, volFBO);
    glViewport(0, 0, volWidth, volHeight);
    volumetricShader.useShaderProgram();
    glUniformMatrix4fv(volInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
    glUniformMatrix4fv(volLightSpaceLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
    glUniform3fv(volCameraPosLoc, 1, glm::value_ptr(myCamera.getPosition()));
    glm::vec3 shaftColor = glm::mix(moonColor, glm::vec3(1.0f, 0.94f, 0.82f) * 2.2f, dayFactor);
    if (!moonEnabled) shaftColor = glm::vec3(0.0f);
    glUniform3fv(volLightColorLoc, 1, glm::value_ptr(shaftColor * 0.12f));
    glUniform1f(volDensityLoc, 0.012f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(volDepthLoc, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glUniform1i(volShadowLoc, 1);
    drawFullscreenQuad();

    // Bloom.
    GLuint bloomSrc = hdrBrightTex;
    for (int iteration = 0; iteration < 2; ++iteration) {
        glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[0]);
        glViewport(0, 0, fbWidth, fbHeight);
        blurShader.useShaderProgram();
        glUniform1i(blurHorizontalLoc, 1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, bloomSrc);
        glUniform1i(blurImageLoc, 0);
        drawFullscreenQuad();

        glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[1]);
        blurShader.useShaderProgram();
        glUniform1i(blurHorizontalLoc, 0);
        glBindTexture(GL_TEXTURE_2D, blurTex[0]);
        glUniform1i(blurImageLoc, 0);
        drawFullscreenQuad();

        bloomSrc = blurTex[1];
    }

    // Final composite: motion blur, shafts, bloom and tone mapping.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbWidth, fbHeight);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    postShader.useShaderProgram();
    glUniform1f(postExposureLoc, exposure);
    glUniform1f(postBloomStrengthLoc, bloomEnabled ? bloomStrength : 0.0f);
    glUniform1f(postMotionBlurLoc, motionBlurStrength);
    glUniform1f(postShaftStrengthLoc, lightShaftsEnabled ? lightShaftStrength : 0.0f);
    glUniformMatrix4fv(postInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
    glUniformMatrix4fv(postPrevViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(prevViewProjection));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, taaTex[taaRead]);
    glUniform1i(postSceneLoc, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomSrc);
    glUniform1i(postBloomLoc, 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, volTex);
    glUniform1i(postShaftLoc, 2);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(postDepthLoc, 3);
    drawFullscreenQuad();
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glm::vec3 clearColor = currentFogColor();
    glClearColor(clearColor.r, clearColor.g, clearColor.b, 1.0f);
}

void renderSkybox() {
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    skyboxShader.useShaderProgram();
    glm::mat4 skyboxView = glm::mat4(glm::mat3(view));
    glUniformMatrix4fv(skyboxProjectionLoc, 1, GL_FALSE, glm::value_ptr(renderProjection));
    glUniformMatrix4fv(skyboxViewLoc, 1, GL_FALSE, glm::value_ptr(skyboxView));
    glUniform3fv(skySunDirLoc, 1, glm::value_ptr(sunDirection));
    glUniform3fv(skyMoonDirLoc, 1, glm::value_ptr(moonDirToSky));
    glm::vec3 horizon = currentFogColor();
    glUniform3fv(skyHorizonLoc, 1, glm::value_ptr(horizon));
    glUniform3fv(skyMoonColorLoc, 1, glm::value_ptr(moonColor));
    glUniform1f(skyTimeLoc, (float)glfwGetTime());
    glUniform1f(skyCloudTimeLoc, cloudTime);
    glUniform1f(skyStarRotationLoc, skyTime / 24.0f * 6.2831853f);
    glUniform1f(skyPollutionLoc, 1.0f);

    glBindVertexArray(skyboxVAO);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);

    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void updateRain(float dt) {
    glm::vec3 cam = myCamera.getPosition();
    float time = (float)glfwGetTime();
    glm::vec3 wind(std::sin(time * 0.7f) * 4.0f, 0.0f, std::cos(time * 0.5f) * 2.5f);

    const GLsizeiptr bufferBytes = (GLsizeiptr)(rainVertices.size() * sizeof(float));
    glBindBuffer(GL_ARRAY_BUFFER, rainVBO);
    // Orphan previous buffer storage and map directly to avoid an extra CPU copy
    glBufferData(GL_ARRAY_BUFFER, bufferBytes, nullptr, GL_STREAM_DRAW);
    float* dst = (float*)glMapBufferRange(GL_ARRAY_BUFFER, 0, bufferBytes,
                                          GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    float* out = dst ? dst : rainVertices.data();

    for (int i = 0; i < RAIN_COUNT; ++i) {
        glm::vec3& drop = rainDrops[i];
        drop.y -= rainSpeeds[i] * dt;
        drop.x += wind.x * dt * 0.5f;
        drop.z += wind.z * dt * 0.5f;
        bool outOfRange = std::abs(drop.x - cam.x) > 55.0f || std::abs(drop.z - cam.z) > 55.0f;
        if (drop.y <= 0.0f) {
            float dx = drop.x - cam.x;
            float dz = drop.z - cam.z;
            if (dx * dx + dz * dz < 30.0f * 30.0f && random01(rng) < 0.18f) {
                spawnRainParticle(glm::vec3(drop.x, 0.03f, drop.z),
                                  glm::vec3((random01(rng) - 0.5f) * 1.2f,
                                            0.6f + random01(rng) * 1.0f,
                                            (random01(rng) - 0.5f) * 1.2f),
                                  0.16f + random01(rng) * 0.12f,
                                  0.10f + random01(rng) * 0.14f, 0.0f);
            }
        }
        if (drop.y <= 0.0f || outOfRange) {
            drop = glm::vec3(cam.x + (random01(rng) * 2.0f - 1.0f) * 55.0f,
                             20.0f + random01(rng) * 45.0f,
                             cam.z + (random01(rng) * 2.0f - 1.0f) * 55.0f);
        }

        float* v = &out[i * 6];
        v[0] = drop.x;        v[1] = drop.y;        v[2] = drop.z;
        v[3] = drop.x - 0.3f + wind.x * 0.2f;
        v[4] = drop.y - 2.4f;
        v[5] = drop.z - 0.1f + wind.z * 0.2f;
    }

    if (dst) {
        glUnmapBuffer(GL_ARRAY_BUFFER);
    } else {
        glBufferSubData(GL_ARRAY_BUFFER, 0, bufferBytes, rainVertices.data());
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void initOpenGLWindow() {
    myWindow.Create(1280, 800, "F1 Night Circuit");
}

void setWindowCallbacks() {
    glfwSetFramebufferSizeCallback(myWindow.getWindow(), windowResizeCallback);
    glfwSetKeyCallback(myWindow.getWindow(), keyboardCallback);
    glfwSetCursorPosCallback(myWindow.getWindow(), mouseCallback);
}

void initImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(myWindow.getWindow(), true);
    ImGui_ImplOpenGL3_Init("#version 410");
}

const char* currentModeLabel() {
    if (driveMode) return "Drive Mode";
    if (cameraTour) return "Presentation Tour";
    if (chaseCamera) return "Chase Camera";
    return "Free Cam";
}

void renderUI() {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.86f);
    ImGui::Begin("F1 Night Control", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

    ImGui::Text("FPS: %.1f | Frame: %.2f ms", io.Framerate, 1000.0f / std::max(io.Framerate, 0.001f));
    ImGui::Text("Mode: %s | Speed: %.1f m/s", currentModeLabel(), std::abs(cars[focusedCar].speed));
    ImGui::Separator();

    ImGui::TextUnformatted("Render Mode");
    if (ImGui::RadioButton("Solid", polygonMode == GL_FILL)) {
        polygonMode = GL_FILL;
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Wireframe", polygonMode == GL_LINE)) {
        polygonMode = GL_LINE;
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Point", polygonMode == GL_POINT)) {
        polygonMode = GL_POINT;
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
        glPointSize(3.0f);
    }
    ImGui::Checkbox("Flat shading", &flatShading);
    ImGui::Separator();

    ImGui::TextUnformatted("Lighting & Atmosphere");
    ImGui::Checkbox("Moon (directional)", &moonEnabled);
    ImGui::Checkbox("Floodlights (point)", &floodlightsEnabled);
    ImGui::Checkbox("Track lights (120)", &trackLightsEnabled);
    ImGui::Text("Pines drawn: %d / %d", visiblePineCount, (int)pineInstances.size());
    ImGui::Checkbox("Car spotlight", &spotlightsEnabled);
    ImGui::Checkbox("Rain", &rainEnabled);
    ImGui::Checkbox("Fog", &fogEnabled);
    ImGui::SliderFloat("Fog density", &fogDensity, 0.0f, 0.01f, "%.4f");
    ImGui::SliderFloat("Exposure", &exposure, 0.2f, 4.0f, "%.2f");
    ImGui::Checkbox("Bloom", &bloomEnabled);
    ImGui::SliderFloat("Bloom strength", &bloomStrength, 0.0f, 3.0f, "%.2f");
    ImGui::SliderFloat("Sky time", &skyTime, 0.0f, 24.0f, "%.2f h");
    ImGui::Checkbox("Animate sky", &skyAnimated);
    ImGui::Separator();

    ImGui::TextUnformatted("Post FX");
    ImGui::Checkbox("SSR", &ssrEnabled);
    ImGui::Checkbox("TAA", &taaEnabled);
    ImGui::SliderFloat("Motion blur", &motionBlurStrength, 0.0f, 1.0f, "%.2f");
    ImGui::Checkbox("Light shafts", &lightShaftsEnabled);
    ImGui::SliderFloat("Shaft strength", &lightShaftStrength, 0.0f, 3.0f, "%.2f");
    ImGui::Checkbox("Parallax", &parallaxEnabled);
    ImGui::Separator();

    ImGui::TextUnformatted("Driving & Pit Stop");
    ImGui::Text("Wetness: %.0f%% | Car: #%d", trackWetness * 100.0f, focusedCar + 1);
    ImGui::SliderFloat("AI Pace", &aiPace, 0.75f, 1.30f, "%.2fx");
    CarState& focus = cars[focusedCar];
    glm::vec3 focusPos(focus.renderPose[3]);
    const TireCompoundInfo& currentTire = TIRE_COMPOUNDS[focus.tireCompound];
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Tires: %s (%.0f%% worn)", currentTire.name, 100.0f * focus.tireWear);
    ImGui::SameLine();
    ImGui::ColorButton("##tireColor", ImVec4(currentTire.color.r, currentTire.color.g, currentTire.color.b, 1.0f),
                       ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(18, 18));
    ImGui::SameLine();
    ImGui::Text("| Next: %s", TIRE_COMPOUNDS[focus.nextTireCompound].name);

    const char* pitStatus = "ON TRACK";
    ImVec4 statusColor(0.75f, 0.82f, 0.90f, 1.0f);
    if (focus.pitStopActive) {
        pitStatus = "SERVICING IN PIT BOX (Changing Tires...)";
        statusColor = ImVec4(1.0f, 0.72f, 0.15f, 1.0f);
    } else if (focus.pitRoute == PitRoute::Entering) {
        pitStatus = "AI ENTERING PIT LANE";
    } else if (focus.pitRoute == PitRoute::Leaving) {
        pitStatus = "AI REJOINING TRACK";
    } else if (focus.pitStopCooldown > 3.2f) {
        pitStatus = "PIT STOP COMPLETE - GO! GO!";
        statusColor = ImVec4(0.25f, 1.0f, 0.45f, 1.0f);
    } else if (isInsidePitBox(focusPos)) {
        pitStatus = "IN PIT BOX (Slow down < 7.5 m/s or press E)";
        statusColor = ImVec4(0.30f, 1.0f, 0.65f, 1.0f);
    } else if (isInsidePitLane(focusPos)) {
        pitStatus = "IN PIT LANE (Enter Red/Yellow Box or press E)";
        statusColor = ImVec4(0.35f, 0.90f, 1.0f, 1.0f);
    }
    ImGui::TextColored(statusColor, "Pit Status: %s", pitStatus);

    float pitProgress = focus.pitStopActive
        ? glm::clamp(focus.pitStopTimer / PIT_STOP_DURATION, 0.0f, 1.0f)
        : (focus.pitStopCooldown > 3.2f ? 1.0f : 0.0f);
    char progBuf[64];
    if (focus.pitStopActive) {
        std::snprintf(progBuf, sizeof(progBuf), "Pit Stop: %.1fs / %.1fs (%.0f%%)",
                      focus.pitStopTimer, PIT_STOP_DURATION, pitProgress * 100.0f);
    } else {
        std::snprintf(progBuf, sizeof(progBuf), "Pit Stops: %d | Ready", focus.pitStopsCompleted);
    }
    ImGui::ProgressBar(pitProgress, ImVec2(260.0f, 0.0f), progBuf);

    if (ImGui::Button("Send Car to Pit Box (G)")) {
        startPitStop(focusedCar, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cycle Next Tire")) {
        focus.nextTireCompound = (focus.nextTireCompound + 1) % (int)TIRE_COMPOUNDS.size();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset Pit")) {
        resetPitState(focusedCar);
    }
    ImGui::Separator();

    ImGui::TextUnformatted("Animations & Camera");
    if (ImGui::Button(carsMoving ? "Pause Animations" : "Resume Animations")) carsMoving = !carsMoving;
    ImGui::SameLine();
    if (ImGui::Button("Reset Car")) resetFocusedCar();
    if (ImGui::Button(chaseCamera ? "Disable Chase Camera" : "Chase Camera")) toggleChaseCamera();
    ImGui::SameLine();
    if (ImGui::Button(cameraTour ? "Stop Presentation Tour" : "Presentation Tour")) toggleCameraTour();

    ImGui::End();
}

void shutdownImGui() {
    if (!ImGui::GetCurrentContext()) return;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void initOpenGLState() {
    glClearColor(fogColor.r, fogColor.g, fogColor.b, 1.0f);
    glViewport(0, 0, myWindow.getWindowDimensions().width, myWindow.getWindowDimensions().height);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_MULTISAMPLE);
}

void initShaders() {
    sceneShader.loadShader("shaders/scene.vert", "shaders/scene.frag");
    depthShader.loadShader("shaders/depth.vert", "shaders/depth.frag");
    rainShader.loadShader("shaders/rain.vert", "shaders/rain.frag");
    rainParticleShader.loadShader("shaders/particles.vert", "shaders/particles.frag");
    skyboxShader.loadShader("shaders/skybox.vert", "shaders/skybox.frag");
    blurShader.loadShader("shaders/blur.vert", "shaders/blur.frag");
    ssrShader.loadShader("shaders/postprocess.vert", "shaders/ssr.frag");
    taaShader.loadShader("shaders/postprocess.vert", "shaders/taa.frag");
    volumetricShader.loadShader("shaders/postprocess.vert", "shaders/volumetric.frag");
    postShader.loadShader("shaders/postprocess.vert", "shaders/postprocess.frag");
}

void initUniforms() {
    sceneShader.useShaderProgram();
    GLuint program = sceneShader.shaderProgram;

    modelLoc = glGetUniformLocation(program, "model");
    viewLoc = glGetUniformLocation(program, "view");
    projectionLoc = glGetUniformLocation(program, "projection");
    normalMatrixLoc = glGetUniformLocation(program, "normalMatrix");
    viewPosLoc = glGetUniformLocation(program, "viewPos");
    flatShadingLoc = glGetUniformLocation(program, "flatShading");
    accentColorLoc = glGetUniformLocation(program, "accentColor");
    accentMixLoc = glGetUniformLocation(program, "accentMix");
    emissiveColorLoc = glGetUniformLocation(program, "emissiveColor");
    ambientColorLoc = glGetUniformLocation(program, "ambientColor");
    dirLightDirectionLoc = glGetUniformLocation(program, "dirLightDirection");
    dirLightColorLoc = glGetUniformLocation(program, "dirLightColor");
    spotLightPosLoc = glGetUniformLocation(program, "spotLightPos");
    spotLightDirectionLoc = glGetUniformLocation(program, "spotLightDirection");
    spotLightColorLoc = glGetUniformLocation(program, "spotLightColor");
    spotInnerCosLoc = glGetUniformLocation(program, "spotInnerCos");
    spotOuterCosLoc = glGetUniformLocation(program, "spotOuterCos");
    lightSpaceMatrixLoc = glGetUniformLocation(program, "lightSpaceMatrix");
    fogColorLoc = glGetUniformLocation(program, "fogColor");
    fogDensityLoc = glGetUniformLocation(program, "fogDensity");
    fogEnabledLoc = glGetUniformLocation(program, "fogEnabled");
    wetnessLoc = glGetUniformLocation(program, "wetness");
    sceneUseInstancingLoc = glGetUniformLocation(program, "useInstancing");

    glm::vec3 ambientColor(0.05f, 0.06f, 0.09f);

    glUniform3fv(ambientColorLoc, 1, glm::value_ptr(ambientColor));
    glUniform3fv(dirLightDirectionLoc, 1, glm::value_ptr(moonDirection));
    glUniform3fv(dirLightColorLoc, 1, glm::value_ptr(moonColor));
    glUniform1f(spotInnerCosLoc, std::cos(glm::radians(16.0f)));
    glUniform1f(spotOuterCosLoc, std::cos(glm::radians(28.0f)));
    glUniform1i(glGetUniformLocation(program, "shadowMap"), 8);
    glUniform3fv(fogColorLoc, 1, glm::value_ptr(fogColor));
    glUniform1i(sceneUseInstancingLoc, 0);

    rainShader.useShaderProgram();
    rainViewProjectionLoc = glGetUniformLocation(rainShader.shaderProgram, "viewProjection");

    rainParticleShader.useShaderProgram();
    rainParticleViewProjectionLoc = glGetUniformLocation(rainParticleShader.shaderProgram, "viewProjection");

    blurShader.useShaderProgram();
    blurImageLoc = glGetUniformLocation(blurShader.shaderProgram, "image");
    blurHorizontalLoc = glGetUniformLocation(blurShader.shaderProgram, "horizontal");

    ssrShader.useShaderProgram();
    ssrSceneLoc = glGetUniformLocation(ssrShader.shaderProgram, "sceneTexture");
    ssrDepthLoc = glGetUniformLocation(ssrShader.shaderProgram, "depthTexture");
    ssrViewProjectionLoc = glGetUniformLocation(ssrShader.shaderProgram, "viewProjection");
    ssrInvViewProjectionLoc = glGetUniformLocation(ssrShader.shaderProgram, "invViewProjection");
    ssrViewLoc = glGetUniformLocation(ssrShader.shaderProgram, "view");
    ssrSkyColorLoc = glGetUniformLocation(ssrShader.shaderProgram, "skyColor");
    ssrCameraPosLoc = glGetUniformLocation(ssrShader.shaderProgram, "cameraPos");
    ssrWetnessLoc = glGetUniformLocation(ssrShader.shaderProgram, "wetness");

    taaShader.useShaderProgram();
    taaCurrentLoc = glGetUniformLocation(taaShader.shaderProgram, "currentTexture");
    taaHistoryLoc = glGetUniformLocation(taaShader.shaderProgram, "historyTexture");
    taaDepthLoc = glGetUniformLocation(taaShader.shaderProgram, "depthTexture");
    taaInvViewProjectionLoc = glGetUniformLocation(taaShader.shaderProgram, "invViewProjection");
    taaPrevViewProjectionLoc = glGetUniformLocation(taaShader.shaderProgram, "prevViewProjection");
    taaBlendLoc = glGetUniformLocation(taaShader.shaderProgram, "blend");

    volumetricShader.useShaderProgram();
    volDepthLoc = glGetUniformLocation(volumetricShader.shaderProgram, "depthTexture");
    volShadowLoc = glGetUniformLocation(volumetricShader.shaderProgram, "shadowMap");
    volInvViewProjectionLoc = glGetUniformLocation(volumetricShader.shaderProgram, "invViewProjection");
    volLightSpaceLoc = glGetUniformLocation(volumetricShader.shaderProgram, "lightSpaceMatrix");
    volCameraPosLoc = glGetUniformLocation(volumetricShader.shaderProgram, "cameraPos");
    volLightColorLoc = glGetUniformLocation(volumetricShader.shaderProgram, "lightColor");
    volDensityLoc = glGetUniformLocation(volumetricShader.shaderProgram, "density");

    sceneShader.useShaderProgram();
    parallaxStrengthLoc = glGetUniformLocation(sceneShader.shaderProgram, "parallaxStrength");
    sceneTileGridLoc = glGetUniformLocation(sceneShader.shaderProgram, "tileGrid");
    sceneTilePixelSizeLoc = glGetUniformLocation(sceneShader.shaderProgram, "tilePixelSize");

    postShader.useShaderProgram();
    postSceneLoc = glGetUniformLocation(postShader.shaderProgram, "sceneTexture");
    postBloomLoc = glGetUniformLocation(postShader.shaderProgram, "bloomTexture");
    postExposureLoc = glGetUniformLocation(postShader.shaderProgram, "exposure");
    postBloomStrengthLoc = glGetUniformLocation(postShader.shaderProgram, "bloomStrength");
    postShaftLoc = glGetUniformLocation(postShader.shaderProgram, "shaftTexture");
    postDepthLoc = glGetUniformLocation(postShader.shaderProgram, "depthTexture");
    postInvViewProjectionLoc = glGetUniformLocation(postShader.shaderProgram, "invViewProjection");
    postPrevViewProjectionLoc = glGetUniformLocation(postShader.shaderProgram, "prevViewProjection");
    postMotionBlurLoc = glGetUniformLocation(postShader.shaderProgram, "motionBlur");
    postShaftStrengthLoc = glGetUniformLocation(postShader.shaderProgram, "lightShaftStrength");
    glUniform1i(postSceneLoc, 0);
    glUniform1i(postBloomLoc, 1);
    glUniform1i(postShaftLoc, 2);
    glUniform1i(postDepthLoc, 3);

    updateProjection(myWindow.getWindowDimensions().width, myWindow.getWindowDimensions().height);
}

bool cameraBlocked(const glm::vec3& position) {
    for (const Aabb& box : colliders) {
        if (position.x > box.min.x - CAMERA_RADIUS && position.x < box.max.x + CAMERA_RADIUS &&
            position.y > box.min.y - CAMERA_RADIUS && position.y < box.max.y + CAMERA_RADIUS &&
            position.z > box.min.z - CAMERA_RADIUS && position.z < box.max.z + CAMERA_RADIUS) {
            return true;
        }
    }
    return false;
}

void moveCameraStep(gps::MOVE_DIRECTION direction, float distance) {
    glm::vec3 before = myCamera.getPosition();
    myCamera.move(direction, distance);

    glm::vec3 target = myCamera.getPosition();
    target.x = std::clamp(target.x, SCENE_MIN.x, SCENE_MAX.x);
    target.z = std::clamp(target.z, SCENE_MIN.z, SCENE_MAX.z);

    glm::vec3 resolved = before;
    if (!cameraBlocked(glm::vec3(target.x, before.y, before.z))) resolved.x = target.x;
    if (!cameraBlocked(glm::vec3(resolved.x, before.y, target.z))) resolved.z = target.z;
    myCamera.setPosition(resolved);
}

void processMovement(float dt) {
    if (driveMode || showUI) return;

    float speed = cameraSpeed * dt;
    if (pressedKeys[GLFW_KEY_LEFT_SHIFT] || pressedKeys[GLFW_KEY_RIGHT_SHIFT]) speed *= 3.0f;

    bool moved = false;
    if (pressedKeys[GLFW_KEY_W]) { moveCameraStep(gps::MOVE_FORWARD, speed); moved = true; }
    if (pressedKeys[GLFW_KEY_S]) { moveCameraStep(gps::MOVE_BACKWARD, speed); moved = true; }
    if (pressedKeys[GLFW_KEY_A]) { moveCameraStep(gps::MOVE_LEFT, speed); moved = true; }
    if (pressedKeys[GLFW_KEY_D]) { moveCameraStep(gps::MOVE_RIGHT, speed); moved = true; }

    if (moved && cameraTour) cameraTour = false;
}

void chaseDesired(const CarState& state, glm::vec3& position, glm::vec3& target) {
    glm::vec3 heading = glm::normalize(glm::vec3(state.renderPose[0][0], 0.0f, state.renderPose[0][2]));
    glm::vec3 chaseDir = heading;
    if (state.manual) {
        float speed = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
        float forwardDot = glm::dot(state.velocity, heading);
        if (speed > 3.0f && forwardDot > 0.0f) {
            glm::vec3 velDir = glm::normalize(glm::vec3(state.velocity.x, 0.0f, state.velocity.z));
            float velWeight = 0.45f * glm::clamp((speed - 3.0f) / 15.0f, 0.0f, 1.0f);
            chaseDir = glm::normalize(glm::mix(heading, velDir, velWeight));
        }
    }
    glm::vec3 carPosition(state.renderPose[3]);
    position = carPosition - chaseDir * (8.0f * state.scale) + glm::vec3(0.0f, 5.5f * state.scale, 0.0f);
    target = carPosition + heading * (5.0f * state.scale) + glm::vec3(0.0f, 1.0f * state.scale, 0.0f);
}

void snapChaseCamera() {
    chaseDesired(cars[focusedCar], chasePosition, chaseTarget);
}

void toggleChaseCamera() {
    if (driveMode) {
        exitDriveMode();
        std::cout << "Chase camera: off | Drive mode: off" << std::endl;
    } else {
        chaseCamera = !chaseCamera;
        if (chaseCamera) {
            cameraTour = false;
            snapChaseCamera();
        }
        std::cout << "Chase camera: " << (chaseCamera ? "on" : "off") << std::endl;
    }
}

void toggleCameraTour() {
    cameraTour = !cameraTour;
    tourTime = 0.0f;
    if (cameraTour) {
        chaseCamera = false;
        if (driveMode) exitDriveMode();
    }
    std::cout << "Camera tour: " << (cameraTour ? "on" : "off") << std::endl;
}

void updateChaseCamera(float dt) {
    glm::vec3 position;
    glm::vec3 target;
    chaseDesired(cars[focusedCar], position, target);

    float blend = 1.0f - std::exp(-6.0f * dt);
    chasePosition = glm::mix(chasePosition, position, blend);
    chaseTarget = glm::mix(chaseTarget, target, blend);
    chasePosition.y = std::max(chasePosition.y, 1.0f);
    myCamera.setView(chasePosition, chaseTarget);
}

void updateCamera(float dt) {
    if (cameraTour) {
        tourTime += dt;
        const glm::vec3 center(0.0f, 0.0f, -25.0f);
        float angle = tourTime * 0.10f;
        glm::vec3 position(
            center.x + std::cos(angle) * 330.0f,
            150.0f + std::sin(tourTime * 0.23f) * 25.0f,
            center.z + std::sin(angle) * 330.0f);
        myCamera.setView(position, center);
    } else if (chaseCamera) {
        updateChaseCamera(dt);
    }

    view = myCamera.getViewMatrix();
}

void setLightUniforms() {
    glm::vec3 lightDirection = currentLightDirection();
    glm::vec3 nightColor = moonColor;
    glm::vec3 dayColor = glm::vec3(1.0f, 0.94f, 0.82f) * 2.2f;
    glm::vec3 dirColor = glm::mix(nightColor, dayColor, dayFactor);
    if (!moonEnabled) dirColor = glm::vec3(0.0f);
    glUniform3fv(dirLightDirectionLoc, 1, glm::value_ptr(lightDirection));
    glUniform3fv(dirLightColorLoc, 1, glm::value_ptr(dirColor));
    glm::vec3 ambient = glm::mix(glm::vec3(0.05f, 0.06f, 0.09f), glm::vec3(0.24f, 0.27f, 0.33f), dayFactor);
    glUniform3fv(ambientColorLoc, 1, glm::value_ptr(ambient));

    const CarState& focus = cars[focusedCar];
    glm::vec3 forward = glm::normalize(glm::vec3(focus.renderPose[0][0], 0.0f, focus.renderPose[0][2]));
    glm::vec3 carPosition(focus.renderPose[3]);
    glm::vec3 spotPosition = carPosition + forward * (3.2f * focus.scale) + glm::vec3(0.0f, 0.8f * focus.scale, 0.0f);
    glm::vec3 spotColor = spotlightsEnabled ? glm::vec3(1.9f, 1.7f, 1.4f) : glm::vec3(0.0f);

    glUniform3fv(spotLightPosLoc, 1, glm::value_ptr(spotPosition));
    glUniform3fv(spotLightDirectionLoc, 1, glm::value_ptr(forward));
    glUniform3fv(spotLightColorLoc, 1, glm::value_ptr(spotColor));
}

void renderShadowPass() {
    glViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
    glClear(GL_DEPTH_BUFFER_BIT);

    depthShader.useShaderProgram();
    glUniformMatrix4fv(depthLightSpaceLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    glCullFace(GL_FRONT);
    auto drawDepth = [](gps::Model3D& model, const glm::mat4& transform) {
        glUniformMatrix4fv(depthModelLoc, 1, GL_FALSE, glm::value_ptr(transform));
        model.Draw(depthShader);
    };
    for (const auto& asset : sceneAssets) {
        drawDepth(asset->model, asset->transform);
    }
    if (containersAsset) drawDepth(containersAsset->model, containersAsset->transform);
    if (towerAsset) drawDepth(towerAsset->model, towerAsset->transform);
    if (pitBoxAsset) drawDepth(pitBoxAsset->model, pitBoxAsset->transform);
    if (pitMechanicAsset) {
        std::array<glm::mat4, 4> mechTransforms;
        computePitMechanicTransforms(mechTransforms);
        for (const glm::mat4& m : mechTransforms) {
            drawDepth(pitMechanicAsset->model, m);
        }
    }
    if (pineTreeAsset && !pineInstances.empty()) {
        glUniformMatrix4fv(depthModelLoc, 1, GL_FALSE, glm::value_ptr(pineTreeAsset->transform));
        glUniform1i(depthUseInstancingLoc, 1);
        if (pineAllInstanceVBO) pineTreeAsset->model.SetInstanceBuffer(pineAllInstanceVBO);
        pineTreeAsset->model.DrawInstanced(depthShader);
        glUniform1i(depthUseInstancingLoc, 0);
    }
    for (const CarState& state : cars) {
        int liv = std::clamp(state.liveryIndex, 0, (int)carBodies.size() - 1);
        if (carBodies[liv]) drawDepth(carBodies[liv]->model, state.bodyTransform);
        for (int i = 0; i < 4; ++i) {
            drawDepth(carWheels[i]->model, state.wheelTransforms[i]);
        }
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glCullFace(GL_BACK);

    // Double-sided objects (billboards, trees, crowd) - render without culling
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    if (billboardsAsset) drawDepth(billboardsAsset->model, billboardsAsset->transform);
    if (treesAsset) drawDepth(treesAsset->model, treesAsset->transform);
    if (crowdAsset) drawDepth(crowdAsset->model, crowdAsset->transform);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbWidth, fbHeight);
}

void renderRain() {
    rainShader.useShaderProgram();
    glm::mat4 viewProjection = renderProjection * view;
    glUniformMatrix4fv(rainViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));

    glBindVertexArray(rainVAO);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_LINES, 0, RAIN_COUNT * 2);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void renderRainParticles() {
    static std::vector<float> data;
    data.clear();
    data.reserve(MAX_RAIN_PARTICLES * 6);

    for (const RainParticle& particle : rainParticles) {
        if (particle.life <= 0.0f) continue;
        float lifeRatio = glm::clamp(particle.life / std::max(particle.maxLife, 0.001f), 0.0f, 1.0f);
        data.push_back(particle.position.x);
        data.push_back(particle.position.y);
        data.push_back(particle.position.z);
        data.push_back(particle.size);
        data.push_back(lifeRatio);
        data.push_back(particle.kind);
    }

    if (data.empty()) return;
    int count = (int)(data.size() / 6);

    rainParticleShader.useShaderProgram();
    glm::mat4 viewProjection = renderProjection * view;
    glUniformMatrix4fv(rainParticleViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));

    glBindVertexArray(rainParticleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainParticleVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(data.size() * sizeof(float)), data.data(), GL_STREAM_DRAW);

    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_POINTS, 0, count);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_PROGRAM_POINT_SIZE);
    glBindVertexArray(0);
}

void renderScene(float dt) {
    static int jitterFrame = 0;
    static const glm::vec2 halton[8] = {
        {0.5f, 0.333333f}, {0.25f, 0.666667f}, {0.75f, 0.111111f}, {0.125f, 0.444444f},
        {0.625f, 0.777778f}, {0.375f, 0.222222f}, {0.875f, 0.555556f}, {0.0625f, 0.888889f}
    };
    glm::vec2 jitter(0.0f);
    if (taaEnabled) jitter = (halton[jitterFrame++ % 8] * 2.0f - 1.0f) / glm::vec2(fbWidth, fbHeight);
    renderProjection = projection;
    renderProjection[2][0] += jitter.x;
    renderProjection[2][1] += jitter.y;

    updateSky(dt);
    updateLightSpaceMatrix();
    renderShadowPass();

    glm::mat4 cullVP = renderProjection * view;
    cullPines(cullVP);
    updateLighting(cullVP, view);

    pineCountTimer += dt;
    if (pineCountTimer > 0.5f) {
        pineCountTimer = 0.0f;
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, pineDrawArgs);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 4, sizeof(int), &visiblePineCount);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, hdrFBO);
    glViewport(0, 0, fbWidth, fbHeight);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    sceneShader.useShaderProgram();
    glUniformMatrix4fv(projectionLoc, 1, GL_FALSE, glm::value_ptr(renderProjection));
    glUniformMatrix4fv(viewLoc, 1, GL_FALSE, glm::value_ptr(view));
    glUniform3fv(viewPosLoc, 1, glm::value_ptr(myCamera.getPosition()));
    glUniform1i(flatShadingLoc, flatShading ? 1 : 0);
    glUniformMatrix4fv(lightSpaceMatrixLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
    glUniform1f(fogDensityLoc, fogDensity);
    glUniform1i(fogEnabledLoc, fogEnabled ? 1 : 0);
    glm::vec3 sceneFog = currentFogColor();
    glUniform3fv(fogColorLoc, 1, glm::value_ptr(sceneFog));
    glUniform1f(wetnessLoc, trackWetness);
    glUniform2i(sceneTileGridLoc, LIGHT_TILE_X, LIGHT_TILE_Y);
    glUniform2f(sceneTilePixelSizeLoc, (float)fbWidth / LIGHT_TILE_X, (float)fbHeight / LIGHT_TILE_Y);
    setLightUniforms();

    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glActiveTexture(GL_TEXTURE0);

    auto drawLit = [](gps::Model3D& model, const glm::mat4& transform, const glm::vec3& accent, float accentMix, float parallax, const glm::vec3& emissive = glm::vec3(0.0f)) {
        glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(transform)));
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(transform));
        glUniformMatrix3fv(normalMatrixLoc, 1, GL_FALSE, glm::value_ptr(normalMatrix));
        glUniform3fv(accentColorLoc, 1, glm::value_ptr(accent));
        glUniform1f(accentMixLoc, accentMix);
        glUniform3fv(emissiveColorLoc, 1, glm::value_ptr(emissive));
        glUniform1f(parallaxStrengthLoc, parallaxEnabled ? parallax : 0.0f);
        model.Draw(sceneShader);
    };
    for (const auto& asset : sceneAssets) {
        bool relief = asset->name == "track" || asset->name == "curbs" ||
                      asset->name == "barriers" || asset->name == "pit_building";
        drawLit(asset->model, asset->transform, glm::vec3(1.0f), 0.0f, relief ? 0.03f : 0.0f);
    }
    if (billboardsAsset) drawLit(billboardsAsset->model, billboardsAsset->transform, glm::vec3(1.0f), 0.0f, 0.0f);
    if (treesAsset) drawLit(treesAsset->model, treesAsset->transform, glm::vec3(1.0f), 0.0f, 0.0f);
    if (containersAsset) drawLit(containersAsset->model, containersAsset->transform, glm::vec3(1.0f), 0.0f, 0.0f);
    if (towerAsset) drawLit(towerAsset->model, towerAsset->transform, glm::vec3(1.0f), 0.0f, 0.0f);
    if (pitBoxAsset) {
        drawLit(pitBoxAsset->model, pitBoxAsset->transform, glm::vec3(1.0f), 0.0f, 0.0f, currentPitSignalColor());
    }
    if (pitMechanicAsset) {
        std::array<glm::mat4, 4> mechTransforms;
        computePitMechanicTransforms(mechTransforms);
        for (const glm::mat4& m : mechTransforms) {
            drawLit(pitMechanicAsset->model, m, glm::vec3(1.0f), 0.0f, 0.0f);
        }
    }
    if (pineTreeAsset && !pineInstances.empty()) {
        glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(pineTreeAsset->transform)));
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(pineTreeAsset->transform));
        glUniformMatrix3fv(normalMatrixLoc, 1, GL_FALSE, glm::value_ptr(normalMatrix));
        glUniform3fv(accentColorLoc, 1, glm::value_ptr(glm::vec3(1.0f)));
        glUniform1f(accentMixLoc, 0.0f);
        glUniform3fv(emissiveColorLoc, 1, glm::value_ptr(glm::vec3(0.0f)));
        glUniform1i(sceneUseInstancingLoc, 1);
        pineTreeAsset->model.SetInstanceBuffer(pineVisibleVBO);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, pineDrawArgs);
        pineTreeAsset->model.DrawInstancedIndirect(sceneShader);
        glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
        glUniform1i(sceneUseInstancingLoc, 0);
    }

    // Animated crowd: subtle vertical oscillation + slight rotation (applause/enthusiasm)
    if (crowdAsset) {
        float t = (float)glfwGetTime();
        float sway = 0.015f * sinf(t * 2.3f) + 0.008f * sinf(t * 3.7f);
        float twist = 0.003f * sinf(t * 1.9f) + 0.002f * cosf(t * 2.8f);
        glm::mat4 crowdTransform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, sway, 0.0f))
                                 * glm::rotate(glm::mat4(1.0f), twist, glm::vec3(0.0f, 1.0f, 0.0f));
        drawLit(crowdAsset->model, crowdTransform, glm::vec3(1.0f), 0.0f, 0.0f);
    }

    float timeNow = (float)glfwGetTime();
    for (int c = 0; c < CAR_COUNT; ++c) {
        const CarState& state = cars[c];
        int liv = std::clamp(state.liveryIndex, 0, (int)carBodies.size() - 1);
        glm::vec3 carPos(state.renderPose[3]);
        bool rainOrPitLight = rainEnabled || state.pitStopActive || isInsidePitLane(carPos);
        glm::vec3 rainLightEmissive(0.0f);
        if (rainOrPitLight) {
            float phase = std::fmod(timeNow * 3.8f + c * 0.23f, 1.0f);
            float strobe = (phase < 0.20f || (phase > 0.30f && phase < 0.50f)) ? 1.0f : 0.12f;
            rainLightEmissive = glm::vec3(6.2f, 0.16f, 0.05f) * strobe;
        }
        if (carBodies[liv]) {
            drawLit(carBodies[liv]->model, state.bodyTransform, state.accentColor, state.accentMix, 0.0f, rainLightEmissive);
        }
        const glm::vec3& tireColor = TIRE_COMPOUNDS[state.tireCompound].color;
        for (int i = 0; i < 4; ++i) {
            drawLit(carWheels[i]->model, state.wheelTransforms[i], tireColor, -0.95f, 0.0f);
        }
    }
    glUniform3fv(emissiveColorLoc, 1, glm::value_ptr(glm::vec3(0.0f)));

    renderSkybox();
    if (rainEnabled) {
        updateRain(dt);
        renderRain();
    }
    updateRainParticles(dt);
    renderRainParticles();

    postProcess();
    prevViewProjection = view * renderProjection;
}

void cleanup() {
    shutdownImGui();
    myWindow.Delete();
}

int main(int argc, const char * argv[]) {
    try {
        initOpenGLWindow();
        initOpenGLState();
        initShaders();
        initModels();
        initShadowResources();
        initUniforms();
        initLighting();
        initPineCulling();
        initSkybox();
        initRain();
        glfwGetFramebufferSize(myWindow.getWindow(), &fbWidth, &fbHeight);
        initPostProcessQuad();
        createPostProcessFBOs(fbWidth, fbHeight);
        setWindowCallbacks();
        initImGui();
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        cleanup();
        return EXIT_FAILURE;
    }

    cursorDisabled = !showUI;
    glfwSetInputMode(myWindow.getWindow(), GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    ignoreMouseUntil = glfwGetTime() + 0.5;

    std::cout << "WASD: move | mouse: look | Shift: boost / handbrake | Tab: capture/release mouse | Space: pause cars\n"
              << "C: drive mode (WASD drive, Shift handbrake) | V: chase camera | R: reset car | B: switch car\n"
              << "P: camera tour | 1/2/3: solid/wire/points | 4: flat/smooth | Z/X: scale car\n"
              << "K: floodlights | L: car spotlight | F: fog | -/=: fog density\n"
              << "O: bloom | [ / ]: exposure | T: sky time | H: UI panel | Esc: quit" << std::endl;

    glCheckError();

    lastFrameTime = (float)glfwGetTime();
    float accumulator = 0.0f;

    while (!glfwWindowShouldClose(myWindow.getWindow())) {
        float now = (float)glfwGetTime();
        deltaTime = std::min(now - lastFrameTime, 0.1f);
        lastFrameTime = now;
        accumulator += deltaTime;

        while (accumulator >= FIXED_DT) {
            snapshotCars();
            if (driveMode) updateManualCar(cars[focusedCar], FIXED_DT);
            updateCars(FIXED_DT);
            processMovement(FIXED_DT);
            accumulator -= FIXED_DT;
        }

        float alpha = accumulator / FIXED_DT;
        for (CarState& state : cars) {
            interpolateCarRenderState(state, alpha);
        }

        updateCamera(deltaTime);
        renderScene(deltaTime);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (showUI) renderUI();
        ImGui::Render();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbWidth, fbHeight);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);

        glfwPollEvents();
        glfwSwapBuffers(myWindow.getWindow());

        glCheckError();
    }

    cleanup();

    return EXIT_SUCCESS;
}
