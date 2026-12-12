#ifndef SWAN_UI_ANIMATION_H
#define SWAN_UI_ANIMATION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int64_t swan_ui_animation_handle;

typedef enum swan_ui_easing {
    SWAN_UI_EASE_LINEAR = 0,
    SWAN_UI_EASE_IN = 1,
    SWAN_UI_EASE_OUT = 2,
    SWAN_UI_EASE_IN_OUT = 3
} swan_ui_easing;

/* Animations are deterministic and advance only when the host supplies elapsed time.
   Handles are process-local and must be destroyed when no longer needed. */
swan_ui_animation_handle swan_ui_animation_create(double from, double to,
                                                    double duration_ms, int32_t easing);
int64_t swan_ui_animation_retarget(swan_ui_animation_handle animation,
                                   double to, double duration_ms, int32_t easing);
double swan_ui_animation_value(swan_ui_animation_handle animation);
int64_t swan_ui_animation_running(swan_ui_animation_handle animation);
int64_t swan_ui_animation_advance(double delta_ms);
int64_t swan_ui_animation_cancel(swan_ui_animation_handle animation);
int64_t swan_ui_animation_destroy(swan_ui_animation_handle animation);

#ifdef __cplusplus
}
#endif
#endif
