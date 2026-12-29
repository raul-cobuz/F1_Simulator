#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/packing.hpp>
#include <cstdint>
#include <type_traits>

namespace gps::packing {
struct Compact {
    std::uint16_t position[3];
    std::int16_t normal[3];
    std::uint16_t uv[2];
};

struct Tiled {
    std::uint16_t position[3];
    std::int16_t normal[3];
    float uv[2];
};

struct Wide {
    float position[3];
    std::uint32_t normal;
    float uv[2];
};

static_assert(sizeof(Compact) == 16 && sizeof(Tiled) == 20 && sizeof(Wide) == 24);

// At most ~1.25 mm rounding per axis. Keep large circuit geometry in floats.
inline bool compactPosition(glm::vec3 extent) {
    return glm::all(glm::lessThanEqual(extent, glm::vec3(160.f)));
}

inline std::uint16_t unorm(float value) {
    return static_cast<std::uint16_t>(glm::clamp(value, 0.f, 1.f) * 65535.f + .5f);
}

template<class Packed>
inline void encode(Packed& out, glm::vec3 position, glm::vec3 normal,
                   glm::vec2 uv, glm::vec3 origin, glm::vec3 extent) {
    for (int i = 0; i < 3; ++i) {
        out.position[i] = extent[i] > 0 ? unorm((position[i] - origin[i]) / extent[i]) : 0;
        out.normal[i] = static_cast<std::int16_t>(glm::round(glm::clamp(normal[i], -1.f, 1.f) * 32767.f));
    }
    for (int i = 0; i < 2; ++i) {
        if constexpr (std::is_same_v<Packed, Compact>) out.uv[i] = unorm(uv[i]);
        else out.uv[i] = uv[i];
    }
}

inline void encode(Wide& out, glm::vec3 position, glm::vec3 normal,
                   glm::vec2 uv, glm::vec3, glm::vec3) {
    out = {{position.x, position.y, position.z},
           glm::packSnorm3x10_1x2(glm::vec4(normal, 0.f)), {uv.x, uv.y}};
}
}
