#pragma once
// fs_tween.h — the timing of the launcher's transitions (docs/DESIGN.md section
// 12). Plain math over seconds of wall time: nothing depends on the game's speed
// or on a frame rate, and a new target replaces the old one from wherever the
// value is, so quick input never queues animations. Tested by
// tests/fs_tween_test.cpp.

#include <algorithm>

namespace fsr::tween {

// An elapsed fraction as a decelerating 0..1.
inline float ease_out(float t) {
    const float left = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - left * left * left;
}

// Eased progress of a transition that began at `start`.
inline float progress(double now, double start, float duration) {
    return ease_out(static_cast<float>((now - start) / duration));
}

// `value` moved toward `target` (both 0..1) by `dt` of a swing that takes
// `duration` end to end.
inline float approach(float value, float target, float dt, float duration) {
    const float step = std::max(dt, 0.0f) / duration;
    return value < target ? std::min(value + step, target) : std::max(value - step, target);
}

struct Box {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
};

inline Box mix(const Box& a, const Box& b, float t) {
    return Box{a.x0 + (b.x0 - a.x0) * t, a.y0 + (b.y0 - a.y0) * t, a.x1 + (b.x1 - a.x1) * t,
               a.y1 + (b.y1 - a.y1) * t};
}

// A box gliding to the latest place it was aimed at.
class Glide {
public:
    // There at once.
    void snap(const Box& to) {
        from_ = to_ = to;
        start_ = -1.0e9;
    }
    // A new destination, leaving from where the box is now.
    void aim(const Box& to, double now, float duration) {
        from_ = at(now, duration);
        to_ = to;
        start_ = now;
    }
    // The same destination moved (scrolling, a resize): keep heading for it.
    void follow(const Box& to) { to_ = to; }
    Box at(double now, float duration) const {
        return mix(from_, to_, progress(now, start_, duration));
    }
    // Still on its way.
    bool moving(double now, float duration) const { return now - start_ < duration; }

private:
    Box from_, to_;
    double start_ = -1.0e9;
};

}  // namespace fsr::tween
