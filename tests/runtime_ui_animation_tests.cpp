#include "argon/ui_animation.h"

#include <cassert>
#include <cmath>

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
    assert(argon_ui_animation_create(0, 1, -1, ARGON_UI_EASE_LINEAR) == 0);
    assert(argon_ui_animation_create(0, 1, 100, 99) == 0);
    const auto linear = argon_ui_animation_create(0, 100, 100, ARGON_UI_EASE_LINEAR);
    assert(linear && near(argon_ui_animation_value(linear), 0));
    assert(argon_ui_animation_running(linear));
    assert(argon_ui_animation_advance(25));
    assert(near(argon_ui_animation_value(linear), 25));
    assert(argon_ui_animation_advance(25));
    assert(near(argon_ui_animation_value(linear), 50));

    // Retargeting starts at the currently sampled value (no discontinuity).
    assert(argon_ui_animation_retarget(linear, 0, 100, ARGON_UI_EASE_LINEAR));
    assert(near(argon_ui_animation_value(linear), 50));
    assert(argon_ui_animation_advance(50));
    assert(near(argon_ui_animation_value(linear), 25));
    assert(argon_ui_animation_advance(1000));
    assert(near(argon_ui_animation_value(linear), 0));
    assert(!argon_ui_animation_running(linear));

    const auto easeIn = argon_ui_animation_create(0, 1, 100, ARGON_UI_EASE_IN);
    const auto easeOut = argon_ui_animation_create(0, 1, 100, ARGON_UI_EASE_OUT);
    assert(easeIn && easeOut);
    assert(argon_ui_animation_advance(50));
    assert(near(argon_ui_animation_value(easeIn), 0.25));
    assert(near(argon_ui_animation_value(easeOut), 0.75));

    const auto immediate = argon_ui_animation_create(2, 8, 0, ARGON_UI_EASE_IN_OUT);
    assert(immediate && near(argon_ui_animation_value(immediate), 8));
    assert(!argon_ui_animation_running(immediate));
    assert(argon_ui_animation_cancel(easeIn));
    assert(!argon_ui_animation_running(easeIn));
    assert(!argon_ui_animation_advance(-1));
    assert(!argon_ui_animation_advance(NAN));

    assert(argon_ui_animation_destroy(linear));
    assert(argon_ui_animation_destroy(easeIn));
    assert(argon_ui_animation_destroy(easeOut));
    assert(argon_ui_animation_destroy(immediate));
    assert(!argon_ui_animation_destroy(linear));
    assert(!argon_ui_animation_running(linear));
    return 0;
}
