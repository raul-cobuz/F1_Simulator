#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>

inline constexpr int MAX_POINT_LIGHTS = 6;
inline constexpr int TRACK_LIGHT_COUNT = 120;
inline constexpr int LIGHT_TILE_X = 16;
inline constexpr int LIGHT_TILE_Y = 10;
inline constexpr int MAX_TILE_LIGHTS = 32;
inline constexpr int SHADOW_SIZE = 2048;
inline constexpr int RAIN_COUNT = 2000;
inline constexpr float CAR_SPEED = 86.5f;
inline constexpr float WHEEL_RADIUS = 0.36f;
inline constexpr float CAMERA_RADIUS = 0.6f;
inline constexpr float CAR_COLLISION_RADIUS = 1.1f;
inline constexpr float DRIVE_MAX_SPEED = 87.0f;
inline constexpr float DRIVE_REVERSE_SPEED = 10.0f;
inline constexpr float DRIVE_ACCEL = 22.0f;
inline constexpr float DRIVE_REVERSE_ACCEL = 14.0f;
inline constexpr float DRIVE_BRAKE = 44.0f;
inline constexpr float DRIVE_DRAG = 4.0f;
inline constexpr float DRIVE_HANDBRAKE_DRAG = 16.0f;
inline constexpr float REVERSE_ENGAGE_DELAY = 0.2f;
inline constexpr float AI_ACCEL = 25.0f;
inline constexpr float AI_BRAKE = 46.0f;
inline constexpr int TICKS_PER_SECOND = 120;
inline constexpr float FIXED_DT = 1.0f / TICKS_PER_SECOND;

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
    glm::vec3 drsDetection{-120.0f, 0.0f, 40.0f};
    glm::vec3 drsStart{-82.0f, 0.0f, 40.0f};
    glm::vec3 drsEnd{105.0f, 0.0f, 40.0f};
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
    std::array<float, 2> tvTunnel{}; // Lap fractions at the tunnel portals.
    std::vector<glm::vec3> waypoints;
};

inline constexpr int TEAM_COUNT = 10;
inline constexpr int CARS_PER_TEAM = 2;
inline constexpr int CAR_COUNT = TEAM_COUNT * CARS_PER_TEAM;

inline constexpr float PIT_STOP_DURATION = 2.8f;
inline constexpr float PIT_SPEED_LIMIT = 80.0f / 3.6f;
inline constexpr float DRS_WET_LIMIT = 0.10f;
inline constexpr float DRS_DRAG_FACTOR = 0.80f;
inline constexpr float ERS_ACCEL = 6.5f;
inline constexpr float ERS_DRAIN_PER_SECOND = 0.12f;
inline constexpr float ERS_REGEN_PER_SPEED_LOST = 0.008f;
inline constexpr float RACE_PENALTY_SECONDS = 5.0f;
inline const glm::vec3 DRS_FLAP_HINGE(-2.19f, 1.02f, 0.0f);
inline constexpr float KERB_WIDTH = 1.5f;
inline constexpr float DRIVE_LATERAL_LIMIT = 48.0f;
inline constexpr float DRIVE_TRACTION_LIMIT = 22.0f;
inline constexpr float LAUNCH_OPT_MIN = 0.68f;   // ~9,375 RPM
inline constexpr float LAUNCH_OPT_MAX = 0.88f;   // ~11,015 RPM
inline constexpr float LAUNCH_OPT_SWEET = 0.78f; // ~10,200 RPM

// 8-speed F1 powertrain & fuel mass model.
inline constexpr int GEAR_COUNT = 8;
inline constexpr float ENGINE_IDLE_RPM = 3800.0f;
inline constexpr float ENGINE_DOWNSHIFT_RPM = 6600.0f;
inline constexpr float ENGINE_SHIFT_RPM = 11500.0f;
inline constexpr float ENGINE_REDLINE_RPM = 12200.0f;
inline constexpr float SHIFT_CUT_DURATION = 0.055f;
inline constexpr float BASE_WHEEL_ACCEL = 16.5f;
// Speed (m/s) at ENGINE_REDLINE_RPM for gears 1..8 (Monza 350-356 km/h F1 stack).
inline constexpr std::array<float, GEAR_COUNT> GEAR_REDLINE_SPEED{{
    28.0f, 41.0f, 53.0f, 64.0f, 74.0f, 83.5f, 92.5f, 101.5f
}};
inline constexpr float DRY_CAR_MASS_KG = 798.0f;
inline constexpr float MAX_FUEL_KG = 110.0f;
inline constexpr float FUEL_KG_PER_LAP = 1.98f;
inline constexpr float QUALI_FUEL_KG = 5.0f;
inline constexpr float PRACTICE_FUEL_KG = 25.0f;

// Engine / ERS power-unit modes. Normal is the calibrated baseline; Save trades
// straight-line pace for fuel and extra ERS harvest, Push does the opposite.
enum class EngineMode { Save, Normal, Push };
inline constexpr int ENGINE_MODE_COUNT = 3;

struct EngineModeInfo {
    const char* name;
    const char* shortName;
    float powerMult;    // ICE wheel acceleration
    float topSpeedMult; // straight-line speed ceiling
    float fuelMult;     // fuel flow on throttle
    float harvestMult;  // ERS regeneration under braking / lift-and-coast
};

inline constexpr std::array<EngineModeInfo, ENGINE_MODE_COUNT> ENGINE_MODES{{
    {"Fuel Save", "SAVE", 0.92f, 0.985f, 0.78f, 1.40f},
    {"Normal",    "NORM", 1.00f, 1.000f, 1.00f, 1.00f},
    {"Push",      "PUSH", 1.06f, 1.012f, 1.24f, 0.70f},
}};

inline const EngineModeInfo& engineModeInfo(EngineMode mode) {
    return ENGINE_MODES[static_cast<size_t>(mode)];
}

// Race fuel load chosen by the player in the race menu.
enum class FuelLoad { Light, Standard, Heavy };

// AI difficulty presets drive pace and racecraft behaviour.
enum class AiDifficulty { Rookie, Amateur, Professional, Legend };
inline constexpr int AI_DIFFICULTY_COUNT = 4;

struct AiDifficultyProfile {
    const char* name;
    float pace;            // default AI pace multiplier
    float aggression;      // 0..1 overtake willingness (speed delta / gap window)
    float defending;       // 0..1 how readily and how long the AI defends
    float mistakeMult;     // scales the corner-mistake probability
    float spaceMargin;     // extra lateral metres left when wheel-to-wheel
    float firstLapCaution; // 0..1 lap-1 / restart restraint
};

inline constexpr std::array<AiDifficultyProfile, AI_DIFFICULTY_COUNT> AI_DIFFICULTIES{{
    {"Rookie",       0.90f, 0.30f, 0.25f, 1.70f, 0.45f, 1.00f},
    {"Amateur",      0.95f, 0.55f, 0.55f, 1.30f, 0.30f, 0.85f},
    {"Professional", 1.00f, 0.75f, 0.80f, 1.00f, 0.15f, 0.65f},
    {"Legend",       1.05f, 0.95f, 1.00f, 0.60f, 0.05f, 0.45f},
}};

struct TireThermalProfile {
    float optimalMin;
    float optimalMax;
    float heatRate;
    float dryHeat; // Extra heat from running rain tires on dry pavement.
};

struct TireCompoundInfo {
    const char* name;
    glm::vec3 color;
    // Grip at 0%, 10%, 35%, 60% and 100% surface water.
    std::array<float, 5> grip;
    float serviceDistance; // metres at nominal load
    TireThermalProfile thermal;
};

inline const std::array<TireCompoundInfo, 5> TIRE_COMPOUNDS{{
    {"Soft (Red)",      {1.00f, 0.14f, 0.12f}, {1.10f, 0.98f, 0.56f, 0.27f, 0.13f}, 39000.0f, {78,  96, 1.18f, 0.0f}},
    {"Medium (Yellow)", {1.00f, 0.84f, 0.06f}, {1.00f, 0.92f, 0.53f, 0.25f, 0.12f}, 60000.0f, {84, 104, 1.03f, 0.0f}},
    {"Hard (White)",    {0.94f, 0.96f, 1.00f}, {0.93f, 0.86f, 0.50f, 0.23f, 0.11f}, 93000.0f, {92, 116, 0.88f, 0.0f}},
    {"Inter (Green)",   {0.12f, 0.90f, 0.34f}, {0.80f, 0.98f, 0.99f, 0.89f, 0.40f}, 60000.0f, {57,  79, 1.08f, 6.0f}},
    {"Wet (Blue)",      {0.12f, 0.45f, 1.00f}, {0.65f, 0.73f, 0.82f, 0.89f, 0.86f}, 66000.0f, {45,  66, 1.12f, 8.5f}}
}};

struct CarSnapshot {
    glm::vec3 position{0.0f};
    float yaw = 0.0f;
    float roll = 0.0f;
    float pitch = 0.0f;
    float steerAngle = 0.0f;
    std::array<float, 4> wheelSpin{};
    float kerbHeight = 0.0f;
    float kerbRoll = 0.0f;
    float speed = 0.0f;
    float drsAngle = 0.0f;
    double progress = 0.0;
};

enum class PitRoute { Racing, Entering, Leaving };
enum class PitAssistMode { Assisted, Manual };
enum class DamageMode { Off, Low, Medium, UltraRealistic };
enum class TrackLimitsMode { Off, Softened, UltraRealistic };
enum class TrackSurface { Asphalt, Kerb, OffTrack };
enum class TractionControl { Off, Medium, Full };
enum class GearboxMode { Automatic, Manual };
enum class SetupPreset { Balanced, MonzaLowDrag, HighDownforce };

enum class PitSuggestionReason {
    None,
    LightRainInters,
    HeavyRainWets,
    DryingSlicks,
    TyreWear,
    Damage,
    SafetyCarWindow,
    Undercut,
    MandatoryStop
};

struct PitCrewSuggestion {
    bool active = false;
    int compound = 1;
    PitSuggestionReason reason = PitSuggestionReason::None;
    float timer = 0.0f;
    float cooldown = 0.0f;
    float evalTimer = 0.0f;
    int refusedCompound = -1;
    PitSuggestionReason refusedReason = PitSuggestionReason::None;
    int refusedAtLap = -100;
    std::string headline;
    std::string detail;
};

struct GarageSetup {
    float frontWing = 20.0f;           // 1..50 (Monza baseline 20)
    float rearWing = 20.0f;            // 1..50 (Monza baseline 20)
    float brakeBias = 56.0f;           // 50..66% front (baseline 56%)
    float frontTyrePsi = 23.0f;        // 21.0..25.0 psi (baseline 23.0)
    float rearTyrePsi = 21.5f;         // 19.5..23.5 psi (baseline 21.5)
    float suspensionStiffness = 5.5f;  // 1..10 (baseline 5.5)
    float differentialLock = 65.0f;    // 50..100% on-throttle (baseline 65%)
};

struct TireState {
    float surfaceTemp = 23.0f;
    float coreTemp = 23.0f;
    float wear = 0.0f;
    float carcassDamage = 0.0f; // 1.0 is a puncture, cleared only by a fresh set
    float graining = 0.0f;
    float blistering = 0.0f;
    float heatExposure = 0.0f;
    float dirt = 0.0f;
    TrackSurface contact = TrackSurface::Asphalt;
};

struct TireWork {
    float speed = 0.0f;
    float distance = 0.0f;
    float longitudinalLoad = 0.0f; // Signed acceleration or braking, normalized at 20 m/s².
    float lateralLoad = 0.0f; // Signed turning load, normalized at 36 m/s².
    float frontSlip = 0.0f;
    float rearSlip = 0.0f;
};

// Normalized arc length on the Catmull-Rom path. Its first waypoint is Start/Finish.
inline constexpr std::array<double, 3> SECTOR_END_T{{1.0 / 3.0, 2.0 / 3.0, 1.0}};
inline constexpr int LAP_TRACE_STEPS = 1024;
inline constexpr double NO_TIME = std::numeric_limits<double>::infinity();

struct SectorTiming {
    double last = NO_TIME;
    double crossedAt = -NO_TIME;
    double deltaToPreviousBest = NO_TIME;
    bool wasSessionBest = false;
    double best = NO_TIME;
    bool wasPersonalBest = false;
};

struct CarTiming {
    double splineT = 0.0;
    int completedLaps = 0; // -1 behind the starting line on the grid
    double trackSpeed = 0.0; // forward speed along the centreline, in m/s
    double lapStartedAt = NO_TIME;
    double sectorStartedAt = NO_TIME;
    size_t nextSector = 0;
    int nextSample = 1;
    double lastLap = NO_TIME;
    double bestLap = NO_TIME;
    bool continuousStep = false;
    std::array<SectorTiming, SECTOR_END_T.size()> sectors;
    std::array<double, LAP_TRACE_STEPS + 1> lapTrace{};
    std::array<double, LAP_TRACE_STEPS + 1> bestTrace{};

    double raceProgress() const { return completedLaps + splineT; }
};

enum class RacePenalty { None, YellowPass, PitSpeeding, JumpStart, TrackLimits, ClosedPit };

struct RaceRules {
    bool drsQualified = false;
    bool drsAvailable = false;
    bool drsActive = false;
    float drsAngle = 0.0f;
    float battery = 1.0f;
    bool boosting = false;
    bool pitLimiter = false;
    bool pitSpeeding = false;
    float slowTime = 0.0f;
    float penaltyTotal = 0.0f;
    float penaltyPending = 0.0f;
    float penaltyHold = 0.0f;
    RacePenalty lastPenalty = RacePenalty::None;
};

struct AiStrategy {
    int decisionLap = -100;
    int overcutBoxLap = -1;
    int pushUntilLap = -100;   // in-lap / out-lap push window for undercut or overcut
    float modeHold = 0;        // hysteresis before the next engine-mode change
    double nextMistakeCheck = 0;
    float recoveryTime = 0;
    unsigned randomState = 1;
};

struct CarState {
    AiStrategy strategy;
    float frontWingDamage = 0;
    float floorDamage = 0;
    float pitServiceDuration = PIT_STOP_DURATION;
    glm::mat4 pose{1.0f};
    glm::mat4 renderPose{1.0f};
    glm::mat4 bodyTransform{1.0f};
    glm::mat4 drsTransform{1.0f};
    std::array<glm::mat4, 4> wheelTransforms{};
    glm::vec3 accentColor{1.0f};
    glm::vec3 helmetAccentColor{1.0f};
    glm::vec3 velocity{0.0f};
    float accentMix = 0.0f;
    float helmetAccentMix = 0.0f;
    float laneOffset = 0.0f;
    float laneNudge = 0.0f;
    float speed = CAR_SPEED;
    float cruiseSpeed = CAR_SPEED;
    float cornerGrip = 37.5f;
    // 8-speed powertrain & fuel state (-1 = R, 0 = N, 1..8 = forward gears).
    int gear = 1;
    float rpm = ENGINE_IDLE_RPM;
    float shiftTimer = 0.0f;
    float fuelKg = PRACTICE_FUEL_KG;
    float initialFuelKg = PRACTICE_FUEL_KG;
    EngineMode engineMode = EngineMode::Normal;
    float lapFuelNormalKg = 0.0f;     // fuel burned this lap, normalised to Normal mode
    float fuelPerLapEstimate = 0.0f;  // measured Normal-mode burn of the last full lap (0 = unknown)
    bool lowFuelWarned = false;
    bool criticalFuelWarned = false;
    double fuelAdviceAt = -1e9;       // last fuel-target radio call
    float audioSlip = 0, audioThrottle = 0, audioImpact = 0;
    float brakeTelemetry = 0;
    std::array<float, 4> brakeHeat{}; // Normalized visual disc temperature.
    float distance = 0.0f;
    float yaw = 0.0f;
    std::array<float, 4> wheelSpin{};
    float kerbDistance = 0.0f;
    float kerbHeight = 0.0f;
    float kerbRoll = 0.0f;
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
    int defendTarget = -1;
    float reverseHoldTime = 0.0f;
    bool reverseArmed = false;
    bool manual = false;
    bool retired = false;
    bool disqualified = false;
    const char* retireReason = "";
    int teamIndex = 0;
    int liveryIndex = 0;
    int tireCompound = 0;
    int nextTireCompound = 0;
    bool explicitPitTyres = false;
    bool boxRequested = false;
    PitRoute pitRoute = PitRoute::Racing;
    glm::vec3 pitEntryPos{0.0f};
    float pitMergeDistance = 0.0f;
    int pitStation = 0;
    bool pitStopActive = false;
    bool pitStopTireChanged = false;
    float pitStopTimer = 0.0f;
    float pitStopCooldown = 0.0f;
    std::array<TireState, 4> tires;
    int pitStopsCompleted = 0;
    glm::vec3 pitStartPos{0.0f};
    float pitStartYaw = 0.0f;
    CarSnapshot prev;
    CarTiming timing;
    RaceRules rules;
    GarageSetup setup;
};

struct TeamInfo {
    const char* name;
    const char* shortCode;
    glm::vec3 crewColor;
    glm::vec3 uiColor;
};

inline const std::array<TeamInfo, TEAM_COUNT> TEAMS{{
    {"Ferrari",      "FER", {0.92f, 0.10f, 0.12f}, {1.00f, 0.36f, 0.36f}},
    {"McLaren",      "MCL", {1.00f, 0.48f, 0.05f}, {1.00f, 0.60f, 0.24f}},
    {"Red Bull",     "RBR", {0.18f, 0.36f, 0.96f}, {0.42f, 0.62f, 1.00f}},
    {"Mercedes",     "MER", {0.08f, 0.82f, 0.75f}, {0.25f, 0.92f, 0.85f}},
    {"Aston Martin", "AMR", {0.08f, 0.68f, 0.46f}, {0.26f, 0.86f, 0.62f}},
    {"Williams",     "WIL", {0.16f, 0.62f, 1.00f}, {0.36f, 0.76f, 1.00f}},
    {"Alpine",       "ALP", {0.94f, 0.36f, 0.66f}, {1.00f, 0.52f, 0.78f}},
    {"Racing Bulls", "RBU", {0.42f, 0.54f, 1.00f}, {0.58f, 0.68f, 1.00f}},
    {"Haas",         "HAA", {0.88f, 0.88f, 0.90f}, {0.92f, 0.92f, 0.94f}},
    {"Audi",         "AUD", {0.92f, 0.24f, 0.18f}, {0.98f, 0.42f, 0.34f}}
}};

struct CarSetup {
    int teamIndex;
    int driverNumber;
    const char* driverName;
    const char* shortName;
    const char* driverCode;
    const char* modelName;
    float speed;
    float cornerGrip;
    float laneOffset;
    float gridOffset;
    int tireCompound;
};

// 2026 F1 20-car staggered grid (10 teams, excluding Cadillac) paired 2 drivers per team.
// Straight-line speeds calibrated to 2025 Monza Speed Trap (345-356 km/h with DRS);
// downforce teams (McLaren/Red Bull/Ferrari) carry higher cornerGrip vs low-drag Audi.
inline const std::array<CarSetup, CAR_COUNT> CAR_SETUPS{{
    {0, 16, "Charles Leclerc",  "C. Leclerc",   "LEC", "car_body",    87.2f, 51.6f, -2.8f,  -11.0f, 0},
    {0, 44, "Lewis Hamilton",   "L. Hamilton",  "HAM", "car_body_2",  87.6f, 51.2f,  2.8f,  -19.0f, 1},
    {1,  1, "Lando Norris",     "L. Norris",    "NOR", "car_body_3",  85.9f, 52.6f, -2.8f,  -27.0f, 0},
    {1, 81, "Oscar Piastri",    "O. Piastri",   "PIA", "car_body_4",  85.9f, 52.2f,  2.8f,  -35.0f, 1},
    {2,  3, "Max Verstappen",   "M. Verstappen","VER", "car_body_5",  86.6f, 52.4f, -2.8f,  -43.0f, 1},
    {2,  6, "Isack Hadjar",     "I. Hadjar",    "HAD", "car_body_6",  87.0f, 50.4f,  2.8f,  -51.0f, 0},
    {3, 63, "George Russell",   "G. Russell",   "RUS", "car_body_7",  86.5f, 51.2f, -2.8f,  -59.0f, 1},
    {3, 12, "Kimi Antonelli",   "K. Antonelli", "ANT", "car_body_8",  86.4f, 50.6f,  2.8f,  -67.0f, 2},
    {4, 14, "Fernando Alonso",  "F. Alonso",    "ALO", "car_body_9",  86.9f, 49.8f, -2.8f,  -75.0f, 1},
    {4, 18, "Lance Stroll",     "L. Stroll",    "STR", "car_body_10", 86.2f, 48.6f,  2.8f,  -83.0f, 2},
    {5, 55, "Carlos Sainz",     "C. Sainz",     "SAI", "car_body_11", 86.7f, 49.6f, -2.8f,  -91.0f, 0},
    {5, 23, "Alex Albon",       "A. Albon",     "ALB", "car_body_12", 85.9f, 49.0f,  2.8f,  -99.0f, 1},
    {6, 10, "Pierre Gasly",     "P. Gasly",     "GAS", "car_body_13", 85.9f, 48.8f, -2.8f, -107.0f, 1},
    {6, 43, "Franco Colapinto", "F. Colapinto", "COL", "car_body_14", 85.7f, 48.0f,  2.8f, -115.0f, 2},
    {7, 30, "Liam Lawson",      "L. Lawson",    "LAW", "car_body_15", 85.7f, 48.5f, -2.8f, -123.0f, 0},
    {7, 41, "Arvid Lindblad",   "A. Lindblad",  "LIN", "car_body_16", 85.8f, 47.8f,  2.8f, -131.0f, 1},
    {8, 87, "Oliver Bearman",   "O. Bearman",   "BEA", "car_body_17", 86.8f, 48.2f, -2.8f, -139.0f, 1},
    {8, 31, "Esteban Ocon",     "E. Ocon",      "OCO", "car_body_18", 86.5f, 47.6f,  2.8f, -147.0f, 2},
    {9, 27, "Nico Hulkenberg",  "N. Hulkenberg","HUL", "car_body_19", 88.4f, 47.2f, -2.8f, -155.0f, 1},
    {9,  5, "Gabriel Bortoleto","G. Bortoleto", "BOR", "car_body_20", 88.4f, 46.6f,  2.8f, -163.0f, 2}
}};

enum class SessionPhase { Menu, Garage, RaceSetup, Qualifying, QualiResults, Grid, Racing, Finished, Practice };
enum class GridMode { Basic, OneShotQuali, KnockoutQuali };

struct DrsZone {
    double detection = 0.0;
    double start = 0.0;
    double end = 0.0;
};

struct RainParticle {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float life = 0.0f;
    float maxLife = 1.0f;
    float size = 0.3f;
    float kind = 0.0f; // 0 = splash, 1 = tire spray, 2 = kerb spark
};
inline constexpr int MAX_RAIN_PARTICLES = 3000;

enum class FollowView { Free, Chase, Cockpit, TCam };

struct HeadMotion {
    float accel = 0, steer = 0, glance = 0, vibrationPhase = 0, speedFraction = 0;
};

struct RacingLineVertex {
    glm::vec3 position;
    glm::vec4 color;
};
inline constexpr int RACING_LINE_POINTS = 61;
using RacingLineMesh = std::array<RacingLineVertex, 2 * RACING_LINE_POINTS>;

inline const glm::vec3 moonColor(0.55f, 0.62f, 0.85f);
inline const glm::vec3 fogColor(0.004f, 0.008f, 0.02f);
