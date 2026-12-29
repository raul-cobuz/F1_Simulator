#include "Graphics.hpp"
#include "GameState.hpp"

namespace Graphics {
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
}
