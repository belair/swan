#include "swan/ui_animation.h"

#include <cassert>
#include <cmath>

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

int main() {
    assert(swan_ui_animation_create(0, 1, -1, SWAN_UI_EASE_LINEAR) == 0);
    assert(swan_ui_animation_create(0, 1, 100, 99) == 0);
    const auto linear = swan_ui_animation_create(0, 100, 100, SWAN_UI_EASE_LINEAR);
    assert(linear && near(swan_ui_animation_value(linear), 0));
    assert(swan_ui_animation_running(linear));
    assert(swan_ui_animation_advance(25));
    assert(near(swan_ui_animation_value(linear), 25));
    assert(swan_ui_animation_advance(25));
    assert(near(swan_ui_animation_value(linear), 50));

    // Retargeting starts at the currently sampled value (no discontinuity).
    assert(swan_ui_animation_retarget(linear, 0, 100, SWAN_UI_EASE_LINEAR));
    assert(near(swan_ui_animation_value(linear), 50));
    assert(swan_ui_animation_advance(50));
    assert(near(swan_ui_animation_value(linear), 25));
    assert(swan_ui_animation_advance(1000));
    assert(near(swan_ui_animation_value(linear), 0));
    assert(!swan_ui_animation_running(linear));

    const auto easeIn = swan_ui_animation_create(0, 1, 100, SWAN_UI_EASE_IN);
    const auto easeOut = swan_ui_animation_create(0, 1, 100, SWAN_UI_EASE_OUT);
    assert(easeIn && easeOut);
    assert(swan_ui_animation_advance(50));
    assert(near(swan_ui_animation_value(easeIn), 0.25));
    assert(near(swan_ui_animation_value(easeOut), 0.75));

    const auto immediate = swan_ui_animation_create(2, 8, 0, SWAN_UI_EASE_IN_OUT);
    assert(immediate && near(swan_ui_animation_value(immediate), 8));
    assert(!swan_ui_animation_running(immediate));
    assert(swan_ui_animation_cancel(easeIn));
    assert(!swan_ui_animation_running(easeIn));
    assert(!swan_ui_animation_advance(-1));
    assert(!swan_ui_animation_advance(NAN));

    assert(swan_ui_animation_destroy(linear));
    assert(swan_ui_animation_destroy(easeIn));
    assert(swan_ui_animation_destroy(easeOut));
    assert(swan_ui_animation_destroy(immediate));
    assert(!swan_ui_animation_destroy(linear));
    assert(!swan_ui_animation_running(linear));
    return 0;
}
