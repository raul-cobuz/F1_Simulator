#pragma once

#include "Assets.hpp"
#include "Camera.hpp"
#include "GameTypes.hpp"
#include "RaceAudio.hpp"
#include "Shader.hpp"
#include "TeamRadio.hpp"
#include "WeatherDirector.hpp"
#include "Window.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

// Scene / rendering globals.
extern glm::vec3 sceneMin;
extern glm::vec3 sceneMax;
extern gps::Window myWindow;
extern gps::Shader sceneShader;
extern gps::Shader depthShader;
extern gps::Shader rainShader;
extern gps::Shader rainParticleShader;
extern gps::Shader skyboxShader;
extern gps::Camera myCamera;
extern glm::mat4 view;
extern glm::mat4 projection;

extern GLint depthModelLoc;
extern GLint depthLightSpaceLoc;
extern GLint rainViewProjectionLoc;
extern GLint skyboxProjectionLoc;
extern GLint skyboxViewLoc;
extern GLint skySunDirLoc;
extern GLint skyMoonDirLoc;
extern GLint skyHorizonLoc;
extern GLint skyMoonColorLoc;
extern GLint skyTimeLoc;
extern GLint skyCloudTimeLoc;
extern GLint skyStarRotationLoc;
extern GLint skyPollutionLoc;

extern std::array<glm::vec3, TEAM_COUNT> pitStations;
extern SceneCoords coords;
extern std::vector<std::unique_ptr<SceneAsset>> sceneAssets;
extern std::array<std::unique_ptr<SceneAsset>, CAR_COUNT> carBodies, carHelmets, carFrontWings;
extern std::array<std::unique_ptr<SceneAsset>, CAR_COUNT> carDrsFlaps;
extern std::array<std::unique_ptr<SceneAsset>, 4> carWheels;
extern std::unique_ptr<SceneAsset> paceCarAsset;
extern std::unique_ptr<SceneAsset> crowdAsset;
extern std::vector<glm::mat4> cornerCrowds;
extern std::array<std::unique_ptr<SceneAsset>, 3> pineTrees;
extern std::unique_ptr<SceneAsset> reducedBody, mediumWheel, lowWheel, reducedCrowd;
extern bool smoothLod;
extern bool lodEnabled;
extern std::array<int, 3> pineLodCounts;
extern std::unique_ptr<SceneAsset> pitBoxAsset;
extern std::unique_ptr<SceneAsset> pitMechanicAsset;
extern std::array<CarState, CAR_COUNT> cars;

// Session / race flow globals.
extern SessionPhase phase;
extern GridMode selectedGridMode;
extern int selectedDriver, raceLaps;
extern int selectedStartTyre;
extern int selectedStartCamera;
extern bool manualClutchMode;
extern bool dynamicWeatherStart;
extern bool showGhostCars;
extern std::array<int, CAR_COUNT> raceGridOrder;
extern int qualiRound;
extern bool qualiComplete;
extern bool qualiPlayerEliminated;
extern int qualiPlayerElimRound;
extern std::array<bool, CAR_COUNT> qualiActive;
extern std::array<double, CAR_COUNT> qualiCurrentTime;
extern std::array<std::array<double, 3>, CAR_COUNT> qualiRoundTimes;
extern std::array<int, CAR_COUNT> qualiEliminatedIn;
extern std::array<float, CAR_COUNT> qualiAiPaceScale;
extern std::vector<int> qualiRoundRanking;
extern float startClock, lightsOutAt, gridRevs, launchRevs;
extern int litStartLights;
extern unsigned startBeepSeq;
extern float startBeepHz;
extern bool clutchHeld;
extern bool clutchArmed;
extern bool jumpStartPenalty;
extern bool launchEvaluated;
extern float launchQuality;
extern float launchWheelspin;
extern std::string launchVerdict;
extern double launchTime, reactionTime, winnerTime;
extern std::array<float, CAR_COUNT> aiReactionDelay;
extern std::array<double, CAR_COUNT> crossTimes, finishTimes;
extern bool finalLapRadioSent;
extern float menuOrbitAngle;
extern int focusedCar;
extern bool carsMoving;
extern float aiPace;
extern AiDifficulty aiDifficulty;
extern FuelLoad playerFuelLoad;
const AiDifficultyProfile& aiProfile();
void applyAiDifficulty(AiDifficulty difficulty);
extern std::vector<Aabb> colliders;
extern std::vector<glm::vec3> splinePoints;
extern std::vector<glm::vec3> splineTangents;
extern std::vector<float> splineArc;
extern float lapLength;
extern double raceTime;
extern double sessionBestLap;
extern std::array<double, SECTOR_END_T.size()> sessionBestSectors;
extern std::array<float, SECTOR_END_T.size()> yellowHold;
extern float trackHalfWidth;
extern DrsZone mainStraightDrs;

// Lighting / sky / post-processing globals.
extern glm::vec3 moonDirection;
extern glm::vec3 moonDirToSky;
extern glm::vec3 sunDirection;
extern float skyTime;
extern bool skyAnimated;
extern float skyTimeScale;
extern float dayFactor;
extern float cloudTime;
extern float fogDensity;
extern bool fogEnabled;
extern float fogFalloff;
extern float fogVariation;
extern glm::mat4 lightSpaceMatrix;
extern GLuint shadowFBO;
extern GLuint shadowMap;
extern gps::Shader blurShader;
extern gps::Shader postShader;
extern gps::Shader ssrShader, ssrResolveShader;
extern gps::Shader taaShader;
extern gps::Shader taauPrepShader;
extern gps::Shader taauShader;
extern gps::Shader taauDirectShader;
extern gps::Shader casShader;
extern gps::Shader volumetricShader;
extern gps::Shader racingLineShader;
extern bool bloomEnabled;
extern float bloomStrength;
extern float exposure;
extern bool autoExposureEnabled;
extern bool ssrEnabled;
extern bool planarReflectionsEnabled;
extern float planarReflectionStrength;
extern bool ssaoEnabled;
extern float ssaoStrength;
extern bool taaEnabled;
extern bool lightShaftsEnabled;
extern bool parallaxEnabled;
extern bool normalMappingEnabled;
extern GLuint detailNormalMap;
extern bool roughnessMappingEnabled;
extern bool clearCoatEnabled;
extern float clearCoatStrength;
extern float clearCoatRoughness;
extern GLuint roughnessMap;
extern float motionBlurStrength;
extern float lightShaftStrength;
extern int fbWidth;
extern int fbHeight;
extern GLuint hdrFBO;
extern GLuint hdrColorTex;
extern GLuint hdrBrightTex;
extern GLuint hdrVelocityTex;
extern GLuint hdrDepthTex;
extern GLuint ssrFBO;
extern GLuint ssrTex;
extern GLuint taaFBO[2];
extern GLuint taaTex[2];
extern int taaWrite;
extern int taaRead;
extern bool taaFirstFrame;
extern glm::mat4 renderProjection;
extern glm::mat4 prevViewProjection;
extern glm::mat4 prevUnjitteredVP;
extern GLuint blurFBO[2];
extern GLuint blurTex[2];
extern GLuint quadVAO;
extern GLuint quadVBO;
extern GLuint racingLineVAO;
extern GLuint racingLineVBO;
extern GLint racingLineViewProjectionLoc;
extern GLint blurHorizontalLoc;
extern GLint blurImageLoc;
extern GLint postSceneLoc;
extern GLint postBloomLoc;
extern GLint postExposureLoc;
extern GLint postBloomStrengthLoc;
extern GLint postDepthLoc;
extern GLint postVelocityLoc;
extern GLint postInvViewProjectionLoc;
extern GLint postPrevViewProjectionLoc;
extern GLint postMotionBlurLoc;
extern GLint taaCurrentLoc;
extern GLint taaHistoryLoc;
extern GLint taaDepthLoc;
extern GLint taaVelocityLoc;
extern GLint taaInvViewProjectionLoc;
extern GLint taaPrevViewProjectionLoc;
extern GLint taaBlendLoc;
extern GLint depthUseInstancingLoc;
extern std::vector<glm::mat4> pineInstances;
extern bool trackLightsEnabled;
extern std::vector<PointLight> trackLights;
extern std::vector<glm::vec4> lightPosRadius;
extern std::vector<glm::vec4> lightColorIntensity;
extern std::vector<int> tileCounts;
extern std::vector<int> tileIndices;
extern bool frustumCullingEnabled;
extern bool occlusionCullingEnabled;
extern bool zPrepassEnabled;
extern gps::CullingStats mainViewStats;
extern int visiblePineCount;
extern GLuint rainVAO;
extern GLuint rainVBO;
extern GLuint skyboxVAO;
extern GLuint skyboxVBO;
extern std::vector<glm::vec3> rainDrops;
extern std::vector<float> rainSpeeds;
extern std::vector<float> rainVertices;
extern std::vector<RainParticle> rainParticles;
extern int rainParticleCursor;
extern std::array<float, CAR_COUNT> sprayAccumulator;
extern GLuint rainParticleVAO;
extern GLuint rainParticleVBO;
extern GLint rainParticleViewProjectionLoc;
extern std::mt19937 rng;
extern std::uniform_real_distribution<float> random01;

// Input / camera / audio / UI globals.
enum class InputAction : int {
    Throttle = 0,
    Brake,
    SteerLeft,
    SteerRight,
    Handbrake,
    Clutch,
    Upshift,
    Downshift,
    Drs,
    Ers,
    PitLimiter,
    CameraCycle,
    Pause,
    Count
};

struct InputBindings {
    static constexpr size_t ACTION_COUNT = static_cast<size_t>(InputAction::Count);
    std::array<int, ACTION_COUNT> keys{};
    std::array<int, ACTION_COUNT> gamepadButtons{};

    InputBindings() { resetDefaults(); }
    void resetDefaults();
    int key(InputAction action) const { return keys[static_cast<size_t>(action)]; }
    int button(InputAction action) const { return gamepadButtons[static_cast<size_t>(action)]; }
    bool keyRebindable(InputAction action) const { return action != InputAction::Pause; }
    bool buttonRebindable(InputAction action) const {
        return action != InputAction::Throttle && action != InputAction::Brake &&
               action != InputAction::SteerLeft && action != InputAction::SteerRight;
    }

    static const char* actionName(InputAction action);
    static const char* keyName(int glfwKey);
    static const char* gamepadButtonName(int button);
};

struct GamepadState {
    enum class InputSource { Auto = 0, Keyboard = 1, Gamepad = 2 };
    InputSource source = InputSource::Auto;
    InputBindings bindings;
    int captureAction = -1;
    bool captureIsGamepad = false;
    bool connected = false;
    bool isGamepad = false;
    int joystickId = -1;
    std::string name;
    float steer = 0.0f;    // +1 left, -1 right
    float throttle = 0.0f; // 0..1
    float brake = 0.0f;    // 0..1
    float glance = 0.0f;   // -1 left, +1 right
    bool handbrake = false;
    bool ersBoost = false;
    bool clutch = false;
    float deadzone = 0.08f;
    float linearity = 1.45f;
    bool invertPedals = false;
    bool rumbleEnabled = true;
    float rumbleStrength = 0.75f;
    float rumbleLow = 0.0f;
    float rumbleHigh = 0.0f;

    bool useKeyboard() const { return source != InputSource::Gamepad; }
    bool useGamepad() const { return source != InputSource::Keyboard; }
    bool isKeyDown(InputAction action) const;
    bool matchesKeyPress(InputAction action, int glfwKey) const;

    static float shapeAxis(float raw, float dz, float gamma) {
        const float mag = std::abs(raw);
        if (mag <= dz) return 0.0f;
        const float norm = std::clamp((mag - dz) / std::max(1.0f - dz, 1e-4f), 0.0f, 1.0f);
        return std::copysign(std::pow(norm, std::clamp(gamma, 1.0f, 3.0f)), raw);
    }
    static float normalizeTrigger(float raw, float dz) {
        const float v = std::clamp((raw + 1.0f) * 0.5f, 0.0f, 1.0f);
        if (v <= dz) return 0.0f;
        return std::clamp((v - dz) / std::max(1.0f - dz, 1e-4f), 0.0f, 1.0f);
    }
};
extern GamepadState gamepad;
void pollGamepadInput();
void updateGamepadRumble(float dt);
void shutdownGamepadRumble();

struct LapRecord {
    double lapTime = NO_TIME;
    std::array<double, 3> sectors{{NO_TIME, NO_TIME, NO_TIME}};
    bool wet = false;
    std::string driver;
};

struct RecordsStore {
    std::map<std::string, std::array<LapRecord, 5>> circuits;
    std::filesystem::path autosavePath;

    bool recordLap(const std::string& circuit, int compound, double lapTime,
                   const std::array<double, 3>& sectors, bool wet, const std::string& driver);
    LapRecord overallBest(const std::string& circuit, int* outCompound = nullptr) const;
    bool load(const std::filesystem::path& path = "records.json");
    bool save(const std::filesystem::path& path = "records.json") const;
    void clear();
};
extern RecordsStore personalRecords;

extern GLboolean pressedKeys[1024];
extern float lastFrameTime;
extern float deltaTime;
extern float cameraSpeed;
extern float mouseSensitivity;
extern bool firstMouse;
extern double lastMouseX;
extern double lastMouseY;
extern double ignoreMouseUntil;
extern bool cursorDisabled;
extern bool cameraTour;
extern FollowView followView;
inline bool onboard() { return followView == FollowView::Cockpit || followView == FollowView::TCam; }
extern HeadMotion headMotion;
extern bool driveMode;
extern glm::vec3 chasePosition;
extern glm::vec3 chaseTarget;
extern float tourTime;
extern bool floodlightsEnabled;
extern bool spotlightsEnabled;
extern bool moonEnabled;
struct WeatherRadioState {
    WeatherPhase previousPhase = WeatherPhase::Clear;
    double refreshIn = 0.0;
    int previousTyreBand = -1;
};

extern WeatherDirector weather;
extern WeatherRadioState weatherRadio;
extern TeamRadio radioChannel;
extern RaceAudio::Mix audioMix;
extern bool audioReady;
extern std::array<ForecastWindow, 6> forecast;
extern bool flatShading;
extern GLenum polygonMode;
extern bool showUI;
extern bool pauseMenuOpen;
extern bool showLiveTiming;
extern bool showBroadcastHud;
extern bool absEnabled;
extern TractionControl tractionControl;
extern GearboxMode gearboxMode;
extern PitAssistMode pitAssistMode;
extern DamageMode damageMode;
extern TrackLimitsMode trackLimitsMode;
extern bool fastForwardToPit;
extern PitCrewSuggestion pitSuggestion;
extern GarageSetup playerSetup;
extern SessionPhase garageReturnPhase;
extern bool showRacingLine;
extern const float& trackWetness;
extern float pitSelectionNotice;
