#pragma once

#include <glm/glm.hpp>
#include <array>
#include <limits>

namespace gps {
struct Bounds {
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{std::numeric_limits<float>::lowest()};

    void include(const glm::vec3& point) {
        low = glm::min(low, point);
        high = glm::max(high, point);
    }
};

struct Frustum {
    std::array<glm::vec4, 6> planes;

    // Extract the OpenGL clip inequalities in the same space as the bounds.
    explicit Frustum(const glm::mat4& clipFromLocal) {
        const auto rows = glm::transpose(clipFromLocal);
        for (int i = 0; i < 3; ++i) {
            planes[2*i] = rows[3] + rows[i];
            planes[2*i+1] = rows[3] - rows[i];
        }
    }

    bool intersects(const Bounds& box) const {
        const glm::vec3 center = (box.low + box.high) * 0.5f;
        const glm::vec3 extent = (box.high - box.low) * 0.5f + glm::vec3(0.01f);
        for (const auto& plane : planes) {
            const float radius = glm::dot(glm::abs(glm::vec3(plane)), extent);
            if (glm::dot(plane, glm::vec4(center, 1.f)) < -radius) return false;
        }
        return true;
    }
};

struct CullingStats {
    unsigned totalTriangles = 0;
    unsigned submittedTriangles = 0;
};
}
