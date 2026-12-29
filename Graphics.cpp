#include "Graphics.hpp"
#include "GameState.hpp"
#include "json.hpp"
#include <fstream>

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

namespace Graphics {
namespace {
float cachedMaxAniso = 0.f;
template <typename T>
void readOpt(const nlohmann::json& j, const char* key, T& dst) {
    auto it = j.find(key);
    if (it != j.end() && !it->is_null()) {
        try { dst = it->get<T>(); } catch (...) {}
    }
}
}

void apply(int level, int percent) {
    quality = std::clamp(level, 0, int(presets.size()) - 1);
    configure(scaling, std::clamp(percent, 50, 100));
    const auto& p = preset();
    fogEnabled = p.fog;
    lightShaftsEnabled = p.shafts;
    planarReflectionsEnabled = p.planar;
    ssrEnabled = p.ssr;
    ssaoEnabled = p.ao;
    bloomEnabled = p.bloom;
    parallaxEnabled = p.parallax;
    motionBlurStrength = p.blur;
    taaEnabled = true;
    taaFirstFrame = true;
}

bool custom() {
    const auto& p = preset();
    return fogEnabled != p.fog || lightShaftsEnabled != p.shafts ||
           planarReflectionsEnabled != p.planar || ssrEnabled != p.ssr ||
           ssaoEnabled != p.ao || bloomEnabled != p.bloom || parallaxEnabled != p.parallax ||
           motionBlurStrength != p.blur || !taaEnabled;
}

float maxAnisotropy() {
    if (cachedMaxAniso <= 0.f) {
        GLfloat value = 1.f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &value);
        if (glGetError() != GL_NO_ERROR || !std::isfinite(value) || value < 1.f) value = 1.f;
        cachedMaxAniso = std::clamp(float(value), 1.f, 16.f);
    }
    return cachedMaxAniso;
}

void applyAnisotropy(unsigned textureId) {
    if (!textureId) return;
    const float level = std::clamp(float(anisotropy), 1.f, maxAnisotropy());
    glBindTexture(GL_TEXTURE_2D, textureId);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, level);
}

void refreshAnisotropy() {
    const float level = std::clamp(float(anisotropy), 1.f, maxAnisotropy());
    auto applyAsset = [level](const std::unique_ptr<SceneAsset>& asset) {
        if (asset) asset->model.ApplyAnisotropy(level);
    };
    for (const auto& asset : sceneAssets) applyAsset(asset);
    for (const auto& asset : carBodies) applyAsset(asset);
    for (const auto& asset : carHelmets) applyAsset(asset);
    for (const auto& asset : carFrontWings) applyAsset(asset);
    for (const auto& asset : carDrsFlaps) applyAsset(asset);
    for (const auto& asset : carWheels) applyAsset(asset);
    for (const auto& asset : pineTrees) applyAsset(asset);
    applyAsset(paceCarAsset);
    applyAsset(crowdAsset);
    applyAsset(reducedBody);
    applyAsset(mediumWheel);
    applyAsset(lowWheel);
    applyAsset(reducedCrowd);
    applyAsset(pitBoxAsset);
    applyAsset(pitMechanicAsset);
    applyAnisotropy(roughnessMap);
    applyAnisotropy(detailNormalMap);
    glBindTexture(GL_TEXTURE_2D, 0);
}

bool loadSettings(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) return false;
    nlohmann::json j;
    try {
        in >> j;
    } catch (...) {
        return false;
    }
    if (!j.is_object()) return false;

    int q = quality;
    int s = manualScale;
    readOpt(j, "quality", q);
    readOpt(j, "scale", s);
    Scaling sc = scaling;
    readOpt(j, "dynamic", sc.automatic);
    readOpt(j, "minScale", sc.minimum);
    readOpt(j, "maxScale", sc.maximum);
    readOpt(j, "targetFps", sc.target);
    sc.minimum = std::clamp(sc.minimum, 50, 100);
    sc.maximum = std::clamp(sc.maximum, sc.minimum, 100);
    if (std::find(targets.begin(), targets.end(), sc.target) == targets.end()) sc.target = 60;

    apply(q, s);
    configure(sc, std::clamp(s, 50, 100));

    std::string up = upscalerName();
    readOpt(j, "upscaler", up);
    upscaler = (up == "TAA" || up == "taa") ? Upscaler::TAA : Upscaler::Temporal;
    readOpt(j, "sharpening", sharpening);
    sharpening = std::clamp(sharpening, 0.f, 1.f);
    readOpt(j, "anisotropy", anisotropy);
    anisotropy = std::clamp(anisotropy, 1, 16);

    int w = windowWidth, h = windowHeight;
    readOpt(j, "windowWidth", w);
    readOpt(j, "windowHeight", h);
    windowWidth = std::clamp(w, 320, 7680);
    windowHeight = std::clamp(h, 200, 4320);

    readOpt(j, "zPrepass", zPrepassEnabled);
    readOpt(j, "taa", taaEnabled);
    readOpt(j, "fog", fogEnabled);
    readOpt(j, "fogDensity", fogDensity);
    readOpt(j, "lightShafts", lightShaftsEnabled);
    readOpt(j, "lightShaftStrength", lightShaftStrength);
    readOpt(j, "planarReflections", planarReflectionsEnabled);
    readOpt(j, "planarReflectionStrength", planarReflectionStrength);
    readOpt(j, "ssr", ssrEnabled);
    readOpt(j, "ssao", ssaoEnabled);
    readOpt(j, "ssaoStrength", ssaoStrength);
    readOpt(j, "bloom", bloomEnabled);
    readOpt(j, "bloomStrength", bloomStrength);
    readOpt(j, "exposure", exposure);
    readOpt(j, "autoExposure", autoExposureEnabled);
    readOpt(j, "parallax", parallaxEnabled);
    readOpt(j, "normalMapping", normalMappingEnabled);
    readOpt(j, "roughnessMapping", roughnessMappingEnabled);
    readOpt(j, "clearCoat", clearCoatEnabled);
    readOpt(j, "clearCoatStrength", clearCoatStrength);
    readOpt(j, "clearCoatRoughness", clearCoatRoughness);
    readOpt(j, "motionBlur", motionBlurStrength);
    readOpt(j, "lod", lodEnabled);
    readOpt(j, "smoothLod", smoothLod);
    readOpt(j, "frustumCulling", frustumCullingEnabled);
    readOpt(j, "occlusionCulling", occlusionCullingEnabled);

    readOpt(j, "abs", absEnabled);
    int tc = static_cast<int>(tractionControl);
    readOpt(j, "tractionControl", tc);
    tractionControl = static_cast<TractionControl>(std::clamp(tc, 0, 2));
    int gb = static_cast<int>(gearboxMode);
    readOpt(j, "gearbox", gb);
    gearboxMode = static_cast<GearboxMode>(std::clamp(gb, 0, 1));
    int pa = static_cast<int>(pitAssistMode);
    readOpt(j, "pitAssist", pa);
    pitAssistMode = static_cast<PitAssistMode>(std::clamp(pa, 0, 1));
    int dm = static_cast<int>(damageMode);
    readOpt(j, "damageMode", dm);
    damageMode = static_cast<DamageMode>(std::clamp(dm, 0, 1));
    int tl = static_cast<int>(trackLimitsMode);
    readOpt(j, "trackLimitsMode", tl);
    trackLimitsMode = static_cast<TrackLimitsMode>(std::clamp(tl, 0, 1));
    readOpt(j, "manualClutch", manualClutchMode);
    readOpt(j, "racingLine", showRacingLine);
    readOpt(j, "liveTiming", showLiveTiming);
    readOpt(j, "broadcastHud", showBroadcastHud);

    readOpt(j, "audioMuted", audioMix.muted);
    readOpt(j, "audioMaster", audioMix.master);
    readOpt(j, "audioEngine", audioMix.engine);
    readOpt(j, "audioEnvironment", audioMix.environment);
    readOpt(j, "audioEffects", audioMix.effects);
    audioMix.master = std::clamp(audioMix.master, 0.f, 1.f);
    audioMix.engine = std::clamp(audioMix.engine, 0.f, 1.f);
    audioMix.environment = std::clamp(audioMix.environment, 0.f, 1.f);
    audioMix.effects = std::clamp(audioMix.effects, 0.f, 1.f);
    readOpt(j, "radioTones", radioChannel.tones);
    readOpt(j, "radioSpeech", radioChannel.speech);
    int inSrc = static_cast<int>(gamepad.source);
    readOpt(j, "inputSource", inSrc);
    gamepad.source = static_cast<GamepadState::InputSource>(std::clamp(inSrc, 0, 2));
    readOpt(j, "controllerDeadzone", gamepad.deadzone);
    readOpt(j, "controllerLinearity", gamepad.linearity);
    readOpt(j, "controllerInvertPedals", gamepad.invertPedals);
    readOpt(j, "controllerRumbleEnabled", gamepad.rumbleEnabled);
    readOpt(j, "controllerRumbleStrength", gamepad.rumbleStrength);
    gamepad.deadzone = std::clamp(gamepad.deadzone, 0.0f, 0.25f);
    gamepad.linearity = std::clamp(gamepad.linearity, 1.0f, 2.5f);
    gamepad.rumbleStrength = std::clamp(gamepad.rumbleStrength, 0.0f, 1.0f);
    if (j.contains("keyBindings") && j["keyBindings"].is_array()) {
        for (size_t i = 0; i < InputBindings::ACTION_COUNT && i < j["keyBindings"].size(); ++i) {
            if (j["keyBindings"][i].is_number_integer() &&
                gamepad.bindings.keyRebindable(static_cast<InputAction>(i))) {
                int k = j["keyBindings"][i].get<int>();
                if (k == -1 || (k > 0 && k < 1024)) gamepad.bindings.keys[i] = k;
            }
        }
    }
    if (j.contains("gamepadBindings") && j["gamepadBindings"].is_array()) {
        for (size_t i = 0; i < InputBindings::ACTION_COUNT && i < j["gamepadBindings"].size(); ++i) {
            if (j["gamepadBindings"][i].is_number_integer() &&
                gamepad.bindings.buttonRebindable(static_cast<InputAction>(i))) {
                int b = j["gamepadBindings"][i].get<int>();
                if (b >= -1 && b <= GLFW_GAMEPAD_BUTTON_LAST) gamepad.bindings.gamepadButtons[i] = b;
            }
        }
    }
    return true;
}

bool saveSettings(const std::filesystem::path& path) {
    nlohmann::json j = {
        {"quality", quality},
        {"scale", manualScale},
        {"dynamic", scaling.automatic},
        {"minScale", scaling.minimum},
        {"maxScale", scaling.maximum},
        {"targetFps", scaling.target},
        {"upscaler", upscalerName()},
        {"sharpening", sharpening},
        {"anisotropy", anisotropy},
        {"windowWidth", windowWidth},
        {"windowHeight", windowHeight},
        {"zPrepass", zPrepassEnabled},
        {"taa", taaEnabled},
        {"fog", fogEnabled},
        {"fogDensity", fogDensity},
        {"lightShafts", lightShaftsEnabled},
        {"lightShaftStrength", lightShaftStrength},
        {"planarReflections", planarReflectionsEnabled},
        {"planarReflectionStrength", planarReflectionStrength},
        {"ssr", ssrEnabled},
        {"ssao", ssaoEnabled},
        {"ssaoStrength", ssaoStrength},
        {"bloom", bloomEnabled},
        {"bloomStrength", bloomStrength},
        {"exposure", exposure},
        {"autoExposure", autoExposureEnabled},
        {"parallax", parallaxEnabled},
        {"normalMapping", normalMappingEnabled},
        {"roughnessMapping", roughnessMappingEnabled},
        {"clearCoat", clearCoatEnabled},
        {"clearCoatStrength", clearCoatStrength},
        {"clearCoatRoughness", clearCoatRoughness},
        {"motionBlur", motionBlurStrength},
        {"lod", lodEnabled},
        {"smoothLod", smoothLod},
        {"frustumCulling", frustumCullingEnabled},
        {"occlusionCulling", occlusionCullingEnabled},
        {"abs", absEnabled},
        {"tractionControl", static_cast<int>(tractionControl)},
        {"gearbox", static_cast<int>(gearboxMode)},
        {"pitAssist", static_cast<int>(pitAssistMode)},
        {"damageMode", static_cast<int>(damageMode)},
        {"trackLimitsMode", static_cast<int>(trackLimitsMode)},
        {"manualClutch", manualClutchMode},
        {"racingLine", showRacingLine},
        {"liveTiming", showLiveTiming},
        {"broadcastHud", showBroadcastHud},
        {"audioMuted", audioMix.muted},
        {"audioMaster", audioMix.master},
        {"audioEngine", audioMix.engine},
        {"audioEnvironment", audioMix.environment},
        {"audioEffects", audioMix.effects},
        {"radioTones", radioChannel.tones},
        {"radioSpeech", radioChannel.speech},
        {"inputSource", static_cast<int>(gamepad.source)},
        {"controllerDeadzone", gamepad.deadzone},
        {"controllerLinearity", gamepad.linearity},
        {"controllerInvertPedals", gamepad.invertPedals},
        {"controllerRumbleEnabled", gamepad.rumbleEnabled},
        {"controllerRumbleStrength", gamepad.rumbleStrength},
        {"keyBindings", gamepad.bindings.keys},
        {"gamepadBindings", gamepad.bindings.gamepadButtons}
    };
    std::ofstream out(path);
    if (!out) return false;
    out << j.dump(2) << '\n';
    return bool(out);
}
}
