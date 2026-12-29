#pragma once
#include <algorithm>

namespace gps {
// Projected diameter in pixels is diameter * focalPixels / distance.
// Compare squared sizes and leave a 10% margin before reversing a switch.
inline int detailLevel(float distanceSquared, float diameter, float focalPixels,
                       float fullPixels, float mediumPixels, int previous) {
    const float size = diameter * focalPixels;
    const float full = fullPixels * (previous == 0 ? 0.9f : 1.f);
    const float medium = mediumPixels * (previous == 2 ? 1.f : 0.9f);
    if (size * size >= distanceSquared * full * full) return 0;
    if (size * size >= distanceSquared * medium * medium) return 1;
    return 2;
}

// Keep at most two levels active. A reversal swaps their roles without
// changing the amount of the finer mesh visible at that instant.
struct DetailTransition {
    int from = 0, target = 0;
    float progress = 1.f;

    bool fading() const { return from != target; }
    int dominant() const { return progress < .5f ? from : target; }

    // The coarser mesh always owns the low noise values, even on reversal.
    float targetMask() const {
        return target > from ? progress : -(1.f - progress);
    }

    void update(int next, float dt, bool snap) {
        if (snap || dt <= 0.f || next > target + 1 || next < target - 1) {
            from = target = next;
            progress = 1.f;
            return;
        }
        if (next != target) {
            if (fading() && next == from) {
                progress = 1.f - progress;
                from = target;
            } else {
                from = dominant();
                progress = 0.f;
            }
            target = next;
        }
        if (fading()) {
            progress = std::min(1.f, progress + dt / .14f);
            if (progress >= 1.f) from = target;
        }
    }
};
}
