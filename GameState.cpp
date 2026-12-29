#include "GameState.hpp"
#include "json.hpp"

#include <cstdio>
#include <fstream>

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
std::array<std::unique_ptr<SceneAsset>, 3> pineTrees;
std::unique_ptr<SceneAsset> reducedBody, mediumWheel, lowWheel, reducedCrowd;
bool smoothLod = true;
bool lodEnabled = true;
std::array<int, 3> pineLodCounts;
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
AiDifficulty aiDifficulty = AiDifficulty::Professional;
FuelLoad playerFuelLoad = FuelLoad::Standard;

const AiDifficultyProfile& aiProfile() {
    return AI_DIFFICULTIES[static_cast<size_t>(aiDifficulty)];
}

void applyAiDifficulty(AiDifficulty difficulty) {
    aiDifficulty = difficulty;
    aiPace = aiProfile().pace;
}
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
float fogFalloff = 0.045f;
float fogVariation = 0.55f;
glm::mat4 lightSpaceMatrix(1.0f);
GLuint shadowFBO = 0;
GLuint shadowMap = 0;

gps::Shader blurShader;
gps::Shader postShader;
gps::Shader ssrShader, ssrResolveShader;
gps::Shader taaShader;
gps::Shader taauPrepShader;
gps::Shader taauShader;
gps::Shader taauDirectShader;
gps::Shader casShader;
gps::Shader volumetricShader;
gps::Shader racingLineShader;
bool bloomEnabled = true;
float bloomStrength = 1.0f;
float exposure = 1.0f;
bool autoExposureEnabled = true;
bool ssrEnabled = true;
bool planarReflectionsEnabled = true;
float planarReflectionStrength = 0.8f;
bool ssaoEnabled = true;
float ssaoStrength = 1.0f;
bool taaEnabled = true;
bool lightShaftsEnabled = true;
bool parallaxEnabled = true;
bool normalMappingEnabled = true;
GLuint detailNormalMap = 0;
bool roughnessMappingEnabled = true;
bool clearCoatEnabled = true;
float clearCoatStrength = 0.8f;
float clearCoatRoughness = 0.2f;
GLuint roughnessMap = 0;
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
GLint postDepthLoc = -1;
GLint postVelocityLoc = -1;
GLint postInvViewProjectionLoc = -1;
GLint postPrevViewProjectionLoc = -1;
GLint postMotionBlurLoc = -1;
GLint taaCurrentLoc = -1;
GLint taaHistoryLoc = -1;
GLint taaDepthLoc = -1;
GLint taaVelocityLoc = -1;
GLint taaInvViewProjectionLoc = -1;
GLint taaPrevViewProjectionLoc = -1;
GLint taaBlendLoc = -1;
GLint depthUseInstancingLoc = -1;
std::vector<glm::mat4> pineInstances;

bool trackLightsEnabled = true;
std::vector<PointLight> trackLights;
std::vector<glm::vec4> lightPosRadius;
std::vector<glm::vec4> lightColorIntensity;
std::vector<int> tileCounts(LIGHT_TILE_X * LIGHT_TILE_Y, 0);
std::vector<int> tileIndices(LIGHT_TILE_X * LIGHT_TILE_Y * MAX_TILE_LIGHTS, 0);

bool frustumCullingEnabled = true;
bool occlusionCullingEnabled = true;
bool zPrepassEnabled = true;
gps::CullingStats mainViewStats;
int visiblePineCount = 0;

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

GamepadState gamepad;
RecordsStore personalRecords;

void InputBindings::resetDefaults() {
    keys[static_cast<size_t>(InputAction::Throttle)] = GLFW_KEY_W;
    keys[static_cast<size_t>(InputAction::Brake)] = GLFW_KEY_S;
    keys[static_cast<size_t>(InputAction::SteerLeft)] = GLFW_KEY_A;
    keys[static_cast<size_t>(InputAction::SteerRight)] = GLFW_KEY_D;
    keys[static_cast<size_t>(InputAction::Handbrake)] = GLFW_KEY_LEFT_SHIFT;
    keys[static_cast<size_t>(InputAction::Clutch)] = GLFW_KEY_LEFT_CONTROL;
    keys[static_cast<size_t>(InputAction::Upshift)] = GLFW_KEY_UP;
    keys[static_cast<size_t>(InputAction::Downshift)] = GLFW_KEY_DOWN;
    keys[static_cast<size_t>(InputAction::Drs)] = GLFW_KEY_Q;
    keys[static_cast<size_t>(InputAction::Ers)] = GLFW_KEY_LEFT_ALT;
    keys[static_cast<size_t>(InputAction::PitLimiter)] = GLFW_KEY_M;
    keys[static_cast<size_t>(InputAction::CameraCycle)] = GLFW_KEY_V;
    keys[static_cast<size_t>(InputAction::Pause)] = -1;

    gamepadButtons.fill(-1);
    gamepadButtons[static_cast<size_t>(InputAction::Handbrake)] = GLFW_GAMEPAD_BUTTON_B;
    gamepadButtons[static_cast<size_t>(InputAction::Clutch)] = GLFW_GAMEPAD_BUTTON_B;
    gamepadButtons[static_cast<size_t>(InputAction::Upshift)] = GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER;
    gamepadButtons[static_cast<size_t>(InputAction::Downshift)] = GLFW_GAMEPAD_BUTTON_LEFT_BUMPER;
    gamepadButtons[static_cast<size_t>(InputAction::Drs)] = GLFW_GAMEPAD_BUTTON_Y;
    gamepadButtons[static_cast<size_t>(InputAction::Ers)] = GLFW_GAMEPAD_BUTTON_A;
    gamepadButtons[static_cast<size_t>(InputAction::PitLimiter)] = GLFW_GAMEPAD_BUTTON_X;
    gamepadButtons[static_cast<size_t>(InputAction::CameraCycle)] = GLFW_GAMEPAD_BUTTON_BACK;
    gamepadButtons[static_cast<size_t>(InputAction::Pause)] = GLFW_GAMEPAD_BUTTON_START;
}

const char* InputBindings::actionName(InputAction action) {
    switch (action) {
    case InputAction::Throttle:    return "Throttle";
    case InputAction::Brake:       return "Brake";
    case InputAction::SteerLeft:   return "Steer Left";
    case InputAction::SteerRight:  return "Steer Right";
    case InputAction::Handbrake:   return "Handbrake";
    case InputAction::Clutch:      return "Clutch";
    case InputAction::Upshift:     return "Shift Up";
    case InputAction::Downshift:   return "Shift Down";
    case InputAction::Drs:         return "Toggle DRS";
    case InputAction::Ers:         return "ERS Boost";
    case InputAction::PitLimiter:  return "Pit Limiter";
    case InputAction::CameraCycle: return "Cycle Camera";
    case InputAction::Pause:       return "Pause Menu";
    default:                       return "Unknown";
    }
}

const char* InputBindings::keyName(int key) {
    if (key < 0) return "Unbound";
    static char buf[16];
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
        buf[0] = static_cast<char>('A' + (key - GLFW_KEY_A));
        buf[1] = '\0';
        return buf;
    }
    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9) {
        buf[0] = static_cast<char>('0' + (key - GLFW_KEY_0));
        buf[1] = '\0';
        return buf;
    }
    switch (key) {
    case GLFW_KEY_SPACE:         return "Space";
    case GLFW_KEY_COMMA:         return ",";
    case GLFW_KEY_MINUS:         return "-";
    case GLFW_KEY_PERIOD:        return ".";
    case GLFW_KEY_SLASH:         return "/";
    case GLFW_KEY_SEMICOLON:     return ";";
    case GLFW_KEY_EQUAL:         return "=";
    case GLFW_KEY_LEFT_BRACKET:  return "[";
    case GLFW_KEY_RIGHT_BRACKET: return "]";
    case GLFW_KEY_TAB:           return "Tab";
    case GLFW_KEY_ENTER:         return "Enter";
    case GLFW_KEY_BACKSPACE:     return "Backspace";
    case GLFW_KEY_UP:            return "Up";
    case GLFW_KEY_DOWN:          return "Down";
    case GLFW_KEY_LEFT:          return "Left";
    case GLFW_KEY_RIGHT:         return "Right";
    case GLFW_KEY_LEFT_SHIFT:    return "LShift";
    case GLFW_KEY_RIGHT_SHIFT:   return "RShift";
    case GLFW_KEY_LEFT_CONTROL:  return "LCtrl";
    case GLFW_KEY_RIGHT_CONTROL: return "RCtrl";
    case GLFW_KEY_LEFT_ALT:      return "LAlt";
    case GLFW_KEY_RIGHT_ALT:     return "RAlt";
    default:
        std::snprintf(buf, sizeof(buf), "Key %d", key);
        return buf;
    }
}

const char* InputBindings::gamepadButtonName(int button) {
    if (button < 0) return "None";
    switch (button) {
    case GLFW_GAMEPAD_BUTTON_A:            return "A / Cross";
    case GLFW_GAMEPAD_BUTTON_B:            return "B / Circle";
    case GLFW_GAMEPAD_BUTTON_X:            return "X / Square";
    case GLFW_GAMEPAD_BUTTON_Y:            return "Y / Triangle";
    case GLFW_GAMEPAD_BUTTON_LEFT_BUMPER:  return "LB / L1";
    case GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER: return "RB / R1";
    case GLFW_GAMEPAD_BUTTON_BACK:         return "Back / View";
    case GLFW_GAMEPAD_BUTTON_START:        return "Start / Menu";
    case GLFW_GAMEPAD_BUTTON_GUIDE:        return "Guide";
    case GLFW_GAMEPAD_BUTTON_LEFT_THUMB:   return "L3";
    case GLFW_GAMEPAD_BUTTON_RIGHT_THUMB:  return "R3";
    case GLFW_GAMEPAD_BUTTON_DPAD_UP:      return "D-Up";
    case GLFW_GAMEPAD_BUTTON_DPAD_RIGHT:   return "D-Right";
    case GLFW_GAMEPAD_BUTTON_DPAD_DOWN:    return "D-Down";
    case GLFW_GAMEPAD_BUTTON_DPAD_LEFT:    return "D-Left";
    default: {
        static char buf[16];
        std::snprintf(buf, sizeof(buf), "Btn %d", button);
        return buf;
    }
    }
}

bool GamepadState::isKeyDown(InputAction action) const {
    if (!useKeyboard()) return false;
    int k = bindings.key(action);
    if (k >= 0 && k < 1024 && pressedKeys[k]) return true;
    if (action == InputAction::Handbrake && k == GLFW_KEY_LEFT_SHIFT && pressedKeys[GLFW_KEY_RIGHT_SHIFT]) return true;
    return false;
}

bool GamepadState::matchesKeyPress(InputAction action, int glfwKey) const {
    if (glfwKey < 0) return false;
    int k = bindings.key(action);
    if (k >= 0 && glfwKey == k) return true;
    if (action == InputAction::Upshift && k == GLFW_KEY_UP && glfwKey == GLFW_KEY_PERIOD) return true;
    if (action == InputAction::Downshift && k == GLFW_KEY_DOWN && glfwKey == GLFW_KEY_COMMA) return true;
    if (action == InputAction::Handbrake && k == GLFW_KEY_LEFT_SHIFT && glfwKey == GLFW_KEY_RIGHT_SHIFT) return true;
    return false;
}

bool RecordsStore::recordLap(const std::string& circuit, int compound, double lapTime,
                             const std::array<double, 3>& sectors, bool wet, const std::string& driver) {
    if (circuit.empty() || !std::isfinite(lapTime) || lapTime <= 0.0) return false;
    int idx = std::clamp(compound, 0, 4);
    auto& arr = circuits[circuit];
    LapRecord& rec = arr[static_cast<size_t>(idx)];
    if (std::isfinite(rec.lapTime) && lapTime >= rec.lapTime) return false;
    rec.lapTime = lapTime;
    rec.sectors = sectors;
    rec.wet = wet;
    rec.driver = driver;
    if (!autosavePath.empty()) save(autosavePath);
    return true;
}

LapRecord RecordsStore::overallBest(const std::string& circuit, int* outCompound) const {
    LapRecord best;
    if (outCompound) *outCompound = -1;
    auto it = circuits.find(circuit);
    if (it == circuits.end()) return best;
    for (int i = 0; i < 5; ++i) {
        const auto& rec = it->second[static_cast<size_t>(i)];
        if (std::isfinite(rec.lapTime) && rec.lapTime < best.lapTime) {
            best = rec;
            if (outCompound) *outCompound = i;
        }
    }
    return best;
}

bool RecordsStore::load(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) return false;
    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return false;
    circuits.clear();
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (!it.value().is_array()) continue;
        auto& arr = circuits[it.key()];
        for (size_t i = 0; i < arr.size() && i < it.value().size(); ++i) {
            const auto& entry = it.value()[i];
            if (!entry.is_object()) continue;
            if (entry.contains("lapTime") && entry["lapTime"].is_number()) {
                double lt = entry["lapTime"].get<double>();
                if (std::isfinite(lt) && lt > 0.0) {
                    arr[i].lapTime = lt;
                    arr[i].wet = entry.value("wet", false);
                    arr[i].driver = entry.value("driver", std::string{});
                    if (entry.contains("sectors") && entry["sectors"].is_array()) {
                        for (size_t s = 0; s < 3 && s < entry["sectors"].size(); ++s) {
                            if (entry["sectors"][s].is_number()) arr[i].sectors[s] = entry["sectors"][s].get<double>();
                        }
                    }
                }
            }
        }
    }
    return true;
}

bool RecordsStore::save(const std::filesystem::path& path) const {
    nlohmann::json root = nlohmann::json::object();
    for (const auto& [circuit, arr] : circuits) {
        nlohmann::json entries = nlohmann::json::array();
        for (const auto& rec : arr) {
            if (!std::isfinite(rec.lapTime) || rec.lapTime <= 0.0) {
                entries.push_back(nlohmann::json::object());
                continue;
            }
            nlohmann::json secs = nlohmann::json::array();
            for (double s : rec.sectors) secs.push_back(std::isfinite(s) ? nlohmann::json(s) : nlohmann::json(nullptr));
            entries.push_back({
                {"lapTime", rec.lapTime},
                {"sectors", secs},
                {"wet", rec.wet},
                {"driver", rec.driver}
            });
        }
        root[circuit] = entries;
    }
    std::ofstream out(path);
    if (!out) return false;
    out << root.dump(2) << '\n';
    return bool(out);
}

void RecordsStore::clear() {
    circuits.clear();
    if (!autosavePath.empty()) save(autosavePath);
}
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
WeatherRadioState weatherRadio{};
TeamRadio radioChannel;
RaceAudio::Mix audioMix;
bool audioReady = false;
std::array<ForecastWindow, 6> forecast = weather.forecast();
bool flatShading = false;
GLenum polygonMode = GL_FILL;
bool showUI = true;
bool pauseMenuOpen = false;
bool showLiveTiming = true;
bool showBroadcastHud = true;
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
