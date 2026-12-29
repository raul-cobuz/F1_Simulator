#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>

namespace Graphics {
struct Preset {
    const char* name;
    int shadowSize, reflectionDivisor, fogCell, rainPercent;
    bool fog, shafts, planar, ssr, ao, bloom, parallax;
    float blur;
};

inline constexpr std::array<Preset, 3> presets{{
    {"Low",    1024, 4, 16,  45, false, false, false, false, false, false, false, 0.f},
    {"Medium", 1536, 3, 14,  70, true,  false, true,  false, true,  true,  false, .2f},
    {"High",   2048, 2, 12, 100, true,  true,  true,  true,  true,  true,  true,  .4f}
}};
inline int quality = 2;
inline int scale = 100;
enum class Upscaler { TAA, Temporal };
inline Upscaler upscaler = Upscaler::Temporal;
inline float sharpening = 0.55f;
inline int anisotropy = 8;
inline int windowWidth = 1280, windowHeight = 800;
inline bool borderlessWindow = false;
inline constexpr std::array<int, 5> targets{30, 60, 90, 120, 144};
struct Scaling {
    bool automatic = false;
    int minimum = 60, maximum = 100, target = 60;
};
inline Scaling scaling;
inline int manualScale = 100;
inline unsigned generation = 0;

// GPU samples arrive several frames late. Only samples from the current
// generation may influence the next step. Hold a larger margin for recovery.
struct ScaleController {
    double average = 0;
    int age = 0, over = 0, under = 0;
    int update(double ms, int current, const Scaling& config, bool gpuTimer = true) {
        if (!config.automatic || !std::isfinite(ms) || ms <= 0) return current;
        const double budget = 1000.0 / config.target;
        const double sample = std::min(ms, budget * 3);
        average = age ? average + .12 * (sample - average) : sample;
        ++age;
        // A VSync-limited wall clock can sit exactly at the budget indefinitely.
        // Reserve time for presentation and short spikes outside GPU passes.
        const double threshold = budget * (gpuTimer ? .82 : 1.06);
        if (average <= threshold) over = 0;
        else over = std::clamp(over + (sample > threshold ? 1 : -1), 0, 5);
        under = average < budget * .67 ? under + 1 : 0;
        int next = current;
        if (over >= 5 && age >= std::clamp(config.target / 8, 8, 12))
            next -= average > budget ? 4 : 3;
        else if (under >= config.target / 2 && age >= config.target)
            next += 3;
        next = std::clamp(next, config.minimum, config.maximum);
        if (next != current) *this = {};
        return next;
    }
};
inline ScaleController controller;
inline void resetTiming() {
    ++generation;
    controller = {};
}
inline void configure(Scaling settings, int fixed) {
    scaling = settings;
    manualScale = fixed;
    scale = settings.automatic ? std::clamp(scale, settings.minimum, settings.maximum) : fixed;
    resetTiming();
}
inline void observe(double ms, unsigned sampleGeneration, bool gpuTimer) {
    if (sampleGeneration != generation) return;
    const int next = controller.update(ms, scale, scaling, gpuTimer);
    if (next != scale) {
        scale = next;
        ++generation;
    }
}
inline int width = 1280, height = 800;
inline const Preset& preset() { return presets[quality]; }
inline const char* upscalerName(Upscaler mode = upscaler) {
    return mode == Upscaler::Temporal ? "Temporal" : "TAA";
}
inline float halton(int index, int base) {
    float result = 0.f, f = 1.f;
    for (int i = index; i > 0; i /= base) {
        f /= float(base);
        result += f * float(i % base);
    }
    return result;
}
inline int jitterPhaseCount(int renderWidth, int nativeWidth, Upscaler mode = upscaler) {
    if (mode != Upscaler::Temporal || renderWidth <= 0 || nativeWidth <= renderWidth) return 8;
    const float ratio = float(nativeWidth) / float(renderWidth);
    return std::clamp(int(std::ceil(8.f * ratio * ratio)), 8, 32);
}
inline float textureMipBias(int renderWidth, int nativeWidth, Upscaler mode = upscaler) {
    if (mode != Upscaler::Temporal || renderWidth <= 0 || nativeWidth <= renderWidth) return 0.f;
    return std::clamp(0.85f * std::log2(float(renderWidth) / float(nativeWidth)), -1.25f, 0.f);
}
inline int scaled(int native, int percent) { return std::max(1, (native * percent + 50) / 100); }
inline int reflection(int pixels) { return (pixels + preset().reflectionDivisor - 1) / preset().reflectionDivisor; }
inline int fogGrid(int pixels, bool mirror = false) {
    const int cell = mirror ? 16 : preset().fogCell;
    return (pixels + cell - 1) / cell;
}

void apply(int level, int percent);
bool custom();
float maxAnisotropy();
void applyAnisotropy(unsigned textureId);
void refreshAnisotropy();
bool loadSettings(const std::filesystem::path& path = "settings.json");
bool saveSettings(const std::filesystem::path& path = "settings.json");
}
