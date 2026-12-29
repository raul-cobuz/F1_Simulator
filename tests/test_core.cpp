#include "CarPhysics.hpp"
#include "GameState.hpp"
#include "GameTypes.hpp"
#include "Frustum.hpp"
#include "LevelOfDetail.hpp"
#include "Graphics.hpp"
#include "MeshPacking.hpp"
#include "Race.hpp"
#include "Track.hpp"

#include <cmath>
#include <cstdio>

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

void checkNear(float actual, float expected, float tolerance, const char* what) {
    if (std::fabs(actual - expected) > tolerance) {
        std::printf("FAIL: %s (expected %.4f, got %.4f)\n", what, expected, actual);
        ++failures;
    }
}

} // namespace

int main() {
    {
        CarState car{};
        car.brakeTelemetry = 1.f;
        for (int i = 0; i < 80; ++i) updateTires(car, TireWork{55.f}, .01f);
        const float hot = car.brakeHeat[0];
        check(hot > .32f && hot <= 1.f && hot > car.brakeHeat[2], "braking heats front-biased discs");
        car.brakeTelemetry = 0.f;
        for (int i = 0; i < 300; ++i) updateTires(car, TireWork{55.f}, .01f);
        check(car.brakeHeat[0] >= 0.f && car.brakeHeat[0] < hot, "coasting cools discs");
    }
    for (int fps : Graphics::targets) {
        Graphics::Scaling config{true, 68, 96, fps};
        Graphics::ScaleController controller;
        int scale = 96;
        const double budget = 1000.0 / fps;
        for (int i = 0; i < fps * 3; ++i) {
            const int previous = scale;
            scale = controller.update(1.4 * budget, scale, config);
            check(scale >= 68 && previous - scale <= 4, "bounded resolution reduction");
        }
        check(scale == 68, "persistent overload reaches minimum");
        for (int i = 0; i < fps * 12; ++i) scale = controller.update(.5 * budget, scale, config);
        check(scale == 96, "sustained headroom restores maximum");
        controller = {};
        for (int i = 0; i < fps * 2; ++i)
            scale = controller.update((i == fps ? 2.0 : .78) * budget, scale, config);
        check(scale == 96, "one slow frame does not lower resolution");
        controller = {};
        for (int i = 0; i < fps * 2; ++i) scale = controller.update(budget, scale, config, false);
        check(scale == 96, "VSync fallback holds scale at the target");
    }
    Graphics::configure({true, 60, 100, 60}, 100);
    const auto oldGeneration = Graphics::generation;
    for (int i = 0; i < 80; ++i) Graphics::observe(25, oldGeneration, true);
    check(Graphics::scale == 96, "late queries cannot trigger repeated reductions");
    Graphics::configure({}, 100);

    // Temporal upscaling helpers: Halton sequence, adaptive jitter phases, and negative mip bias.
    checkNear(Graphics::halton(1, 2), 0.5f, 1e-6f, "halton base-2 sample 1");
    checkNear(Graphics::halton(2, 2), 0.25f, 1e-6f, "halton base-2 sample 2");
    checkNear(Graphics::halton(3, 2), 0.75f, 1e-6f, "halton base-2 sample 3");
    checkNear(Graphics::halton(1, 3), 1.f / 3.f, 1e-6f, "halton base-3 sample 1");
    checkNear(Graphics::halton(2, 3), 2.f / 3.f, 1e-6f, "halton base-3 sample 2");
    check(Graphics::jitterPhaseCount(1920, 1920, Graphics::Upscaler::Temporal) == 8, "native scale uses 8 jitter phases");
    check(Graphics::jitterPhaseCount(1152, 1920, Graphics::Upscaler::Temporal) == 23, "60% scale expands jitter phases");
    check(Graphics::jitterPhaseCount(960, 1920, Graphics::Upscaler::Temporal) == 32, "50% scale caps jitter phases at 32");
    check(Graphics::jitterPhaseCount(1152, 1920, Graphics::Upscaler::TAA) == 8, "legacy TAA keeps 8 jitter phases");
    checkNear(Graphics::textureMipBias(1920, 1920, Graphics::Upscaler::Temporal), 0.f, 1e-6f, "native scale has zero mip bias");
    checkNear(Graphics::textureMipBias(1152, 1920, Graphics::Upscaler::TAA), 0.f, 1e-6f, "legacy TAA has zero mip bias");
    check(Graphics::textureMipBias(1152, 1920, Graphics::Upscaler::Temporal) < -0.5f &&
          Graphics::textureMipBias(1152, 1920, Graphics::Upscaler::Temporal) > -1.0f,
          "temporal upscaling applies conservative negative mip bias");

    // Persistent settings round-trip via JSON.
    const std::filesystem::path tmpSettings = std::filesystem::temp_directory_path() / "f1sim_test_settings.json";
    std::filesystem::remove(tmpSettings);
    Graphics::apply(1, 75);
    Graphics::configure({true, 65, 95, 90}, 75);
    Graphics::upscaler = Graphics::Upscaler::TAA;
    Graphics::sharpening = 0.35f;
    Graphics::anisotropy = 16;
    autoExposureEnabled = false;
    zPrepassEnabled = false;
    audioMix.master = 0.42f;
    gearboxMode = GearboxMode::Manual;
    check(Graphics::saveSettings(tmpSettings), "saveSettings writes JSON file");
    Graphics::apply(2, 100);
    Graphics::configure({false, 60, 100, 60}, 100);
    Graphics::upscaler = Graphics::Upscaler::Temporal;
    Graphics::sharpening = 0.55f;
    Graphics::anisotropy = 4;
    autoExposureEnabled = true;
    zPrepassEnabled = true;
    audioMix.master = 1.0f;
    gearboxMode = GearboxMode::Automatic;
    check(Graphics::loadSettings(tmpSettings), "loadSettings reads JSON file");
    check(Graphics::quality == 1 && Graphics::manualScale == 75, "restored quality and scale");
    check(Graphics::scaling.automatic && Graphics::scaling.minimum == 65 &&
          Graphics::scaling.maximum == 95 && Graphics::scaling.target == 90,
          "restored dynamic scaling config");
    check(Graphics::upscaler == Graphics::Upscaler::TAA, "restored upscaler");
    checkNear(Graphics::sharpening, 0.35f, 1e-5f, "restored CAS sharpening");
    check(Graphics::anisotropy == 16, "restored anisotropy");
    check(!autoExposureEnabled, "restored autoExposureEnabled");
    check(!zPrepassEnabled, "restored zPrepassEnabled");
    checkNear(audioMix.master, 0.42f, 1e-5f, "restored audioMix.master");
    check(gearboxMode == GearboxMode::Manual, "restored gearboxMode");
    std::filesystem::remove(tmpSettings);
    Graphics::apply(2, 100);
    Graphics::configure({}, 100);
    Graphics::upscaler = Graphics::Upscaler::Temporal;
    Graphics::sharpening = 0.55f;
    Graphics::anisotropy = 8;
    autoExposureEnabled = true;
    zPrepassEnabled = true;

    // Gamepad/wheel axis shaping and trigger normalization.
    checkNear(GamepadState::shapeAxis(0.05f, 0.08f, 1.5f), 0.0f, 1e-6f, "deadzone zeros small stick drift");
    checkNear(GamepadState::shapeAxis(1.0f, 0.08f, 1.5f), 1.0f, 1e-6f, "full right stick hits +1");
    checkNear(GamepadState::shapeAxis(-1.0f, 0.08f, 1.5f), -1.0f, 1e-6f, "full left stick hits -1");
    check(GamepadState::shapeAxis(0.54f, 0.08f, 2.0f) < GamepadState::shapeAxis(0.54f, 0.08f, 1.0f),
          "higher steering curve softens center sensitivity");
    checkNear(GamepadState::normalizeTrigger(-1.0f, 0.04f), 0.0f, 1e-6f, "released trigger is 0");
    checkNear(GamepadState::normalizeTrigger(1.0f, 0.04f), 1.0f, 1e-6f, "full trigger is 1");

    // Exercise a flat mesh with a negative origin and one near-maximum span.
    const glm::vec3 origin(-80, 2, -4), extent(160, 0, 5), vertex(1.235f, 2, .4f);
    const glm::vec3 normal = glm::normalize(glm::vec3(-1, .2f, .8f));
    gps::packing::Compact compact;
    gps::packing::encode(compact, vertex, normal, {0, 1}, origin, extent);
    for (int i = 0; i < 3; ++i) {
        checkNear(origin[i] + extent[i] * (compact.position[i] / 65535.f), vertex[i],
                  .00125f, "packed position error budget");
        checkNear(compact.normal[i] / 32767.f, normal[i], .00002f, "signed normal");
    }
    check(compact.uv[0] == 0 && compact.uv[1] == 65535, "texture endpoints");
    gps::packing::Tiled tiled;
    gps::packing::encode(tiled, vertex, normal, {-2.25f, 47.f}, origin, extent);
    check(tiled.uv[0] == -2.25f && tiled.uv[1] == 47.f, "repeating UVs preserved");
    gps::packing::Wide wide;
    gps::packing::encode(wide, vertex, normal, {0, 1}, origin, extent);
    check(!gps::packing::compactPosition({2000, 1, 200}) && wide.position[0] == vertex.x,
          "circuit geometry retains precision");
    check(glm::length(glm::vec3(glm::unpackSnorm3x10_1x2(wide.normal)) - normal) < .002f,
          "packed circuit normals");

    // A one-metre object projects to 10 px at 100 m for a 1000 px focal length.
    using gps::detailLevel;
    check(detailLevel(0, 1, 1000, 10, 5, 2) == 0, "near objects regain full detail");
    check(detailLevel(105*105, 1, 1000, 10, 5, 0) == 0 &&
          detailLevel(105*105, 1, 1000, 10, 5, 1) == 1, "stable high/medium boundary");
    check(detailLevel(210*210, 1, 1000, 10, 5, 1) == 1 &&
          detailLevel(210*210, 1, 1000, 10, 5, 2) == 2, "stable medium/low boundary");
    check(detailLevel(300*300, 1, 1000, 10, 5, 0) == 2 &&
          detailLevel(300*300, 1, 3200, 10, 5, 2) == 0, "zoom restores distant detail");
    check(detailLevel(300*300, 1, 1000, 10, 0, 0) == 1, "two-level crowd selection");

    gps::DetailTransition fade;
    fade.update(1, .035f, false);
    check(fade.fading() && fade.dominant() == 0, "LOD fade starts on the original mesh");
    checkNear(fade.progress, .25f, .001f, "time-based LOD coverage");
    checkNear(fade.targetMask(), .25f, .001f, "coarse LOD takes low noise values");
    fade.update(0, .007f, false);
    checkNear(fade.targetMask(), -.20f, .001f, "reversing preserves the dither pattern");
    check(fade.from == 1 && fade.target == 0, "LOD reversal exchanges the meshes");
    checkNear(fade.progress, .80f, .001f, "LOD reversal keeps coverage continuous");
    fade.update(0, .05f, false);
    check(!fade.fading() && fade.dominant() == 0, "completed LOD draws only one mesh");
    fade.update(2, .016f, false);
    check(!fade.fading() && fade.dominant() == 2, "large zoom skips intermediate levels");
    fade.update(1, .016f, true);
    check(!fade.fading() && fade.dominant() == 1, "camera cut resets active LOD");

    // Occlusion proxies must enclose every part after rotation, scaling and translation.
    const gps::Bounds part{{-1, -2, -3}, {2, 4, 5}};
    glm::mat4 pose(1.f);
    pose[0] = glm::vec4(0, 0, -2, 0);
    pose[1] = glm::vec4(0, -1, 0, 0);
    pose[2] = glm::vec4(1, 0, 0, 0);
    pose[3] = glm::vec4(10, 5, 1, 1);
    gps::Bounds group;
    group.include(part, pose);
    check(group.low == glm::vec3(7, 1, -3) && group.high == glm::vec3(15, 7, 3),
          "occlusion bounds transform all axes");
    group.include(part, glm::mat4(1.f));
    group.include(gps::Bounds{}, pose);
    check(group.low == part.low && group.high == glm::vec3(15, 7, 5),
          "occlusion bounds combine parts and ignore empty models");

    // surfaceGrip interpolates between the compound's dry and wet grip values.
    const TireCompoundInfo& soft = TIRE_COMPOUNDS[0];
    checkNear(surfaceGrip(soft, 0.0f), 1.10f, 1e-5f, "soft dry grip");
    checkNear(surfaceGrip(soft, 0.10f), 0.98f, 1e-5f, "soft grip at 10% water");
    checkNear(surfaceGrip(soft, 1.0f), 0.13f, 1e-5f, "soft full-wet grip");
    check(surfaceGrip(soft, 0.5f) < surfaceGrip(soft, 0.2f), "grip falls as water rises");

    // temperatureGrip peaks inside the tyre's optimal window and falls off outside it.
    TireState tyre;
    const TireThermalProfile& thermal = soft.thermal;
    tyre.surfaceTemp = tyre.coreTemp = (thermal.optimalMin + thermal.optimalMax) * 0.5f;
    checkNear(temperatureGrip(tyre, thermal), 1.0f, 1e-5f, "optimal tyre temperature grip");
    tyre.surfaceTemp = tyre.coreTemp = 0.0f;
    checkNear(temperatureGrip(tyre, thermal), 0.57f, 1e-4f, "cold tyre grip penalty");
    tyre.surfaceTemp = tyre.coreTemp = 200.0f;
    checkNear(temperatureGrip(tyre, thermal), 0.62f, 1e-4f, "overheated tyre grip penalty");

    // averageTireWear is the mean of the four tyre wear values.
    CarState car;
    car.tires[0].wear = 0.0f;
    car.tires[1].wear = 0.25f;
    car.tires[2].wear = 0.50f;
    car.tires[3].wear = 1.0f;
    checkNear(averageTireWear(car), 0.4375f, 1e-6f, "average tyre wear");

    // Catmull-Rom passes through its control points and is linear for collinear points.
    const glm::vec3 p0(0.0f), p1(1.0f, 0.0f, 0.0f), p2(2.0f, 0.0f, 0.0f), p3(3.0f, 0.0f, 0.0f);
    checkNear(catmullRom(p0, p1, p2, p3, 0.0f).x, 1.0f, 1e-5f, "spline start point");
    checkNear(catmullRom(p0, p1, p2, p3, 1.0f).x, 2.0f, 1e-5f, "spline end point");
    checkNear(catmullRom(p0, p1, p2, p3, 0.5f).x, 1.5f, 1e-5f, "spline midpoint");
    checkNear(catmullRomTangent(p0, p1, p2, p3, 0.0f).x, 1.0f, 1e-5f, "spline tangent");

    // wrapAngle keeps headings in [-pi, pi].
    const float pi = 3.14159265f;
    checkNear(wrapAngle(3.0f * pi), pi, 1e-5f, "wrap positive angles");
    checkNear(wrapAngle(-3.0f * pi), -pi, 1e-5f, "wrap negative angles");
    checkNear(wrapAngle(0.5f), 0.5f, 1e-6f, "leave small angles alone");

    // forwardLapGap returns the forward distance on a looping lap.
    checkNear(static_cast<float>(forwardLapGap(0.90, 0.10)), 0.20f, 1e-5f, "lap gap across the line");
    checkNear(static_cast<float>(forwardLapGap(0.10, 0.90)), 0.80f, 1e-5f, "lap gap within a lap");
    checkNear(static_cast<float>(forwardLapGap(0.25, 0.25)), 0.0f, 1e-6f, "zero lap gap");

    // A split must compare to the reference that existed before this crossing.
    CarTiming split;
    startTimedLap(split, 0);
    split.sectors[0].best = 21.0;
    recordTimingSegment(split, 0, SECTOR_END_T[0], 0, 20);
    check(split.sectors[0].crossedAt == 20.0 && split.sectors[0].deltaToPreviousBest == -1.0,
          "sector delta captured before updating personal best");
    recordTimingSegment(split, SECTOR_END_T[0], SECTOR_END_T[1], 20, 42);
    check(!std::isfinite(split.sectors[1].deltaToPreviousBest), "first split has no delta");

    // sectorAt maps progress onto the three timing sectors.
    check(sectorAt(0.0) == 0, "sector before first split");
    check(sectorAt(0.5) == 1, "sector between first and second split");
    check(sectorAt(0.9) == 2, "sector after second split");
    check(sectorAt(1.0) == 3, "sector at the finish line");

    // Drag reduction from DRS.
    checkNear(aerodynamicDrag(50.0f, true) / aerodynamicDrag(50.0f, false), 0.80f, 1e-5f, "DRS drag ratio");

    // isPitting covers both an active stop and entering/leaving the pit lane.
    CarState pitCar;
    check(!isPitting(pitCar), "car on track is not pitting");
    pitCar.pitRoute = PitRoute::Entering;
    check(isPitting(pitCar), "car entering the pits is pitting");
    pitCar.pitRoute = PitRoute::Racing;
    pitCar.pitStopActive = true;
    check(isPitting(pitCar), "car in a pit stop is pitting");

    // GamepadState input source selection gates keyboard vs gamepad/wheel cleanly.
    GamepadState gp;
    check(gp.useKeyboard() && gp.useGamepad(), "Auto mode accepts both keyboard and gamepad");
    gp.source = GamepadState::InputSource::Keyboard;
    check(gp.useKeyboard() && !gp.useGamepad(), "Keyboard mode ignores gamepad input");
    gp.source = GamepadState::InputSource::Gamepad;
    check(!gp.useKeyboard() && gp.useGamepad(), "Gamepad mode ignores keyboard driving input");
    checkNear(GamepadState::shapeAxis(0.05f, 0.08f, 1.45f), 0.0f, 1e-6f, "deadzone zeroes small stick noise");
    checkNear(GamepadState::normalizeTrigger(1.0f, 0.04f), 1.0f, 1e-5f, "full trigger normalizes to 1");

    // InputBindings remap and restore defaults cleanly.
    InputBindings bindings;
    check(bindings.key(InputAction::Throttle) == GLFW_KEY_W, "default throttle key is W");
    check(bindings.button(InputAction::Drs) == GLFW_GAMEPAD_BUTTON_Y, "default DRS button is Y");
    bindings.keys[static_cast<size_t>(InputAction::Drs)] = GLFW_KEY_E;
    bindings.gamepadButtons[static_cast<size_t>(InputAction::Upshift)] = GLFW_GAMEPAD_BUTTON_X;
    check(bindings.key(InputAction::Drs) == GLFW_KEY_E, "custom key binding updates");
    check(bindings.button(InputAction::Upshift) == GLFW_GAMEPAD_BUTTON_X, "custom gamepad binding updates");
    bindings.resetDefaults();
    check(bindings.key(InputAction::Drs) == GLFW_KEY_Q, "resetDefaults restores DRS key");
    check(bindings.button(InputAction::Upshift) == GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER, "resetDefaults restores upshift button");

    // RecordsStore tracks personal bests per circuit and compound and persists JSON.
    RecordsStore store;
    const std::array<double, 3> sFast{{24.1, 28.5, 25.0}};
    const std::array<double, 3> sSlow{{25.0, 29.0, 25.5}};
    check(store.recordLap("Autodromo Nazionale Monza", 0, 77.6, sFast, false, "LEC"), "first soft lap sets PB");
    check(!store.recordLap("Autodromo Nazionale Monza", 0, 79.5, sSlow, false, "LEC"), "slower soft lap does not overwrite PB");
    check(store.recordLap("Autodromo Nazionale Monza", 1, 78.2, sSlow, false, "HAM"), "faster medium lap sets compound PB");
    int bestComp = -1;
    LapRecord overall = store.overallBest("Autodromo Nazionale Monza", &bestComp);
    check(bestComp == 0 && std::fabs(overall.lapTime - 77.6) < 1e-6, "overallBest finds fastest compound");
    const std::filesystem::path tmpRecords = std::filesystem::temp_directory_path() / "f1_sim_test_records.json";
    check(store.save(tmpRecords), "RecordsStore saves JSON");
    RecordsStore loadedStore;
    check(loadedStore.load(tmpRecords), "RecordsStore loads JSON");
    LapRecord reloaded = loadedStore.overallBest("Autodromo Nazionale Monza", &bestComp);
    check(bestComp == 0 && std::fabs(reloaded.lapTime - 77.6) < 1e-6 && reloaded.driver == "LEC",
          "reloaded record preserves lap time and driver");
    std::error_code ec;
    std::filesystem::remove(tmpRecords, ec);

    if (failures == 0) {
        std::printf("All core unit tests passed.\n");
    }
    return failures == 0 ? 0 : 1;
}
