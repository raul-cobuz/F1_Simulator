#pragma once
#include <algorithm>
#include <array>

namespace Graphics {
struct Preset {
    const char* name;
    int shadowSize, reflectionDivisor, fogCell, rainPercent;
    bool fog, shafts, planar, ssr, ao, bloom, parallax;
    float blur;
};

inline constexpr std::array<Preset, 3> presets{{
    {"Low",    1024, 4, 16,  45, false, false, false, false, false, false, false, 0.f},
    {"Medium", 1536, 3, 12,  70, true,  false, true,  false, true,  true,  false, .2f},
    {"High",   2048, 2,  8, 100, true,  true,  true,  true,  true,  true,  true,  .4f}
}};
inline int quality = 2;
inline int scale = 100;
inline int width = 1280, height = 800;
inline const Preset& preset() { return presets[quality]; }
inline int scaled(int native, int percent) { return std::max(1, (native * percent + 50) / 100); }
inline int reflection(int pixels) { return (pixels + preset().reflectionDivisor - 1) / preset().reflectionDivisor; }
inline int fogGrid(int pixels) { return (pixels + preset().fogCell - 1) / preset().fogCell; }

void apply(int level, int percent);
bool custom();
}
