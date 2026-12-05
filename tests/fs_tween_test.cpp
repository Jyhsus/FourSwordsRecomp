// fs_tween_test.cpp — the timing of the launcher's transitions (fs_tween.h):
// it ends on time at any frame rate and a new target takes over from wherever
// the value is.

#include <cmath>
#include <cstdio>

#include "fs_tween.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

}  // namespace

int main() {
    using namespace fsr::tween;

    check(near(ease_out(-1.0f), 0.0f) && near(ease_out(0.0f), 0.0f), "eases from 0");
    check(near(ease_out(1.0f), 1.0f) && near(ease_out(9.0f), 1.0f), "eases to 1 and stays");
    check(ease_out(0.25f) > 0.25f, "moves most at the start");
    check(near(progress(10.0, 10.0, 0.1f), 0.0f), "starts at 0");
    check(near(progress(10.5, 10.0, 0.1f), 1.0f), "done after its duration");

    // The same wall time, in few frames or many.
    float slow = 0.0f, fast = 0.0f;
    for (int i = 0; i < 3; ++i) slow = approach(slow, 1.0f, 0.02f, 0.12f);
    for (int i = 0; i < 12; ++i) fast = approach(fast, 1.0f, 0.005f, 0.12f);
    check(near(slow, 0.5f) && near(fast, 0.5f), "independent of the frame rate");
    check(near(approach(0.9f, 1.0f, 5.0f, 0.12f), 1.0f), "never overshoots up");
    check(near(approach(0.1f, 0.0f, 5.0f, 0.12f), 0.0f), "never overshoots down");
    check(near(approach(0.5f, 0.0f, 0.03f, 0.12f), 0.25f), "turns back from where it is");
    check(near(approach(0.5f, 1.0f, -1.0f, 0.12f), 0.5f), "a negative step does nothing");

    const Box a{0.0f, 0.0f, 10.0f, 10.0f}, b{100.0f, 0.0f, 110.0f, 10.0f},
        c{0.0f, 100.0f, 10.0f, 110.0f};
    Glide glide;
    glide.snap(a);
    check(near(glide.at(0.0, 0.1f).x0, 0.0f), "snaps");
    check(!glide.moving(0.0, 0.1f), "a snapped box is not moving");
    glide.aim(b, 1.0, 0.1f);
    check(near(glide.at(1.0, 0.1f).x0, 0.0f), "leaves from where it was");
    check(near(glide.at(1.2, 0.1f).x0, 100.0f), "arrives");
    check(glide.moving(1.05, 0.1f) && !glide.moving(1.2, 0.1f), "moves for its duration");
    // A second move halfway: no jump, no queue, and only the newest place.
    glide.snap(a);
    glide.aim(b, 2.0, 0.1f);
    const Box middle = glide.at(2.03, 0.1f);
    glide.aim(c, 2.03, 0.1f);
    check(near(glide.at(2.03, 0.1f).x0, middle.x0), "retargets without a jump");
    check(near(glide.at(2.14, 0.1f).x0, 0.0f) && near(glide.at(2.14, 0.1f).y0, 100.0f),
          "ends on the latest target, one duration later");
    // Many moves in a row still finish one duration after the last.
    double now = 3.0;
    for (int i = 0; i < 20; ++i, now += 0.01) glide.aim(i % 2 ? b : c, now, 0.1f);
    check(near(glide.at(now - 0.01 + 0.1, 0.1f).x0, 100.0f), "rapid moves do not accumulate");
    // A target that scrolls is followed without starting over.
    glide.snap(a);
    glide.aim(b, 5.0, 0.1f);
    glide.follow(c);
    check(near(glide.at(5.2, 0.1f).y0, 100.0f), "follows a moving target");

    if (failures) return 1;
    std::puts("fs_tween: OK");
    return 0;
}
