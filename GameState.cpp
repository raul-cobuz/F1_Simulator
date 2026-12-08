#include "GameState.hpp"

glm::vec3 sceneMin(-230.0f, 0.0f, -150.0f);
glm::vec3 sceneMax(240.0f, 120.0f, 90.0f);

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
GLint objectAlphaLoc;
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

std::array<glm::vec3, TEAM_COUNT> pitStations{{
    {-63, 0, 55.5f}, {-49, 0, 55.5f}, {-35, 0, 55.5f}, {-21, 0, 55.5f}, { -7, 0, 55.5f},
    {  7, 0, 55.5f}, { 21, 0, 55.5f}, { 35, 0, 55.5f}, { 49, 0, 55.5f}, { 63, 0, 55.5f}
}};

SceneCoords coords;
std::vector<std::unique_ptr<SceneAsset>> sceneAssets;
std::array<std::unique_ptr<SceneAsset>, CAR_COUNT> carBodies, carHelmets, carFrontWings;
std::array<std::unique_ptr<SceneAsset>, CAR_COUNT> carDrsFlaps;
std::array<std::unique_ptr<SceneAsset>, 4> carWheels;
std::unique_ptr<SceneAsset> paceCarAsset;
std::unique_ptr<SceneAsset> crowdAsset;
std::vector<glm::mat4> cornerCrowds;
std::unique_ptr<SceneAsset> pineTreeAsset;
std::unique_ptr<SceneAsset> pitBoxAsset;
std::unique_ptr<SceneAsset> pitMechanicAsset;
std::array<CarState, CAR_COUNT> cars;

SessionPhase phase = SessionPhase::Menu;
GridMode selectedGridMode = GridMode::Basic;
int selectedDriver = 0, raceLaps = 5;
int selectedStartTyre = 0;       // 0 = Soft, 1 = Medium, 2 = Hard
int selectedStartCamera = 0;     // 0 = Chase, 1 = Cockpit, 2 = T-Cam
bool manualClutchMode = false;   // false = Auto Clutch (Ctrl optional), true = Manual Left Ctrl
bool dynamicWeatherStart = true; // true = Dynamic Monza weather, false = Clear Dry
bool showGhostCars = true;       // Show translucent ghost rivals during Qualifying
std::array<int, CAR_COUNT> raceGridOrder{{
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19
}};
// Qualifying state: qualiRound = 0 (One-Shot), 1 (Q1), 2 (Q2), 3 (Q3)
int qualiRound = 0;
bool qualiComplete = false;
bool qualiPlayerEliminated = false;
int qualiPlayerElimRound = 0;
std::array<bool, CAR_COUNT> qualiActive{};
std::array<double, CAR_COUNT> qualiCurrentTime{};
std::array<std::array<double, 3>, CAR_COUNT> qualiRoundTimes{}; // [car][0=Q1/OneShot, 1=Q2, 2=Q3]
std::array<int, CAR_COUNT> qualiEliminatedIn{};                 // 0 = not eliminated, 1 = Q1, 2 = Q2
std::array<float, CAR_COUNT> qualiAiPaceScale{};
std::vector<int> qualiRoundRanking; // Ranked car indices for the round that just finished
float startClock = 0, lightsOutAt = 0, gridRevs = 0, launchRevs = 0;
int litStartLights = 0;
unsigned startBeepSeq = 0;
float startBeepHz = 523.0f;
bool clutchHeld = false;
bool clutchArmed = false;
bool jumpStartPenalty = false;
bool launchEvaluated = false;
float launchQuality = 1.0f;
float launchWheelspin = 0.0f;
std::string launchVerdict;
double launchTime = 0, reactionTime = NO_TIME, winnerTime = NO_TIME;
std::array<float, CAR_COUNT> aiReactionDelay{};
std::array<double, CAR_COUNT> crossTimes, finishTimes;
bool finalLapRadioSent = false;
float menuOrbitAngle = 0.55f;
int focusedCar = 0;
bool carsMoving = true;
float aiPace = 1.00f;
std::vector<Aabb> colliders;
std::vector<glm::vec3> splinePoints;
std::vector<glm::vec3> splineTangents;
std::vector<float> splineArc;
float lapLength = 0.0f;
double raceTime = 0.0;
double sessionBestLap = NO_TIME;
std::array<double, SECTOR_END_T.size()> sessionBestSectors{{NO_TIME, NO_TIME, NO_TIME}};
std::array<float, SECTOR_END_T.size()> yellowHold{};
float trackHalfWidth = 7.0f;
DrsZone mainStraightDrs;

glm::vec3 moonDirection = glm::normalize(glm::vec3(0.25f, -0.9f, 0.2f));
glm::vec3 moonDirToSky = -moonDirection;
glm::vec3 sunDirection = glm::normalize(glm::vec3(0.0f, -1.0f, 0.0f));
float skyTime = 0.5f;                 // hours, 0..24 (0.5 = night, matching the original lighting)
bool skyAnimated = false;
float skyTimeScale = 0.08f;           // hours per second when animated
float dayFactor = 0.0f;
float cloudTime = 0.0f;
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
gps::Shader racingLineShader;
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
GLuint hdrVelocityTex = 0;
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
glm::mat4 prevUnjitteredVP(1.0f);
GLuint blurFBO[2] = {0, 0};
GLuint blurTex[2] = {0, 0};
GLuint quadVAO = 0;
GLuint quadVBO = 0;
GLuint racingLineVAO = 0;
GLuint racingLineVBO = 0;
GLint racingLineViewProjectionLoc = -1;
GLint blurHorizontalLoc = -1;
GLint blurImageLoc = -1;
GLint postSceneLoc = -1;
GLint postBloomLoc = -1;
GLint postExposureLoc = -1;
GLint postBloomStrengthLoc = -1;
GLint postShaftLoc = -1;
GLint postDepthLoc = -1;
GLint postVelocityLoc = -1;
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
GLint taaVelocityLoc = -1;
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
GLint prevModelLoc = -1;
GLint currUnjitteredVPLoc = -1;
GLint prevUnjitteredVPLoc = -1;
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
FollowView followView = FollowView::Free;
HeadMotion headMotion;
bool driveMode = false;
glm::vec3 chasePosition(0.0f);
glm::vec3 chaseTarget(0.0f);
float tourTime = 0.0f;
bool floodlightsEnabled = true;
bool spotlightsEnabled = true;
bool moonEnabled = true;
WeatherDirector weather;
TeamRadio radioChannel;
RaceAudio::Mix audioMix;
bool audioReady = false;
std::array<ForecastWindow, 6> forecast = weather.forecast();
bool flatShading = false;
GLenum polygonMode = GL_FILL;
bool showUI = true;
bool pauseMenuOpen = false;
bool showLiveTiming = true;
bool absEnabled = true;
TractionControl tractionControl = TractionControl::Medium;
GearboxMode gearboxMode = GearboxMode::Automatic;
PitAssistMode pitAssistMode = PitAssistMode::Assisted;
DamageMode damageMode = DamageMode::UltraRealistic;
TrackLimitsMode trackLimitsMode = TrackLimitsMode::UltraRealistic;
bool fastForwardToPit = false;
PitCrewSuggestion pitSuggestion{};
GarageSetup playerSetup{};
SessionPhase garageReturnPhase = SessionPhase::Menu;
bool showRacingLine = false;
const float& trackWetness = weather.wetness;
float pitSelectionNotice = 0.0f;
