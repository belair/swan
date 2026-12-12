#ifndef ARGON_UI_ANIMATION_H
#define ARGON_UI_ANIMATION_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int64_t argon_ui_animation_handle;

typedef enum argon_ui_easing {
    ARGON_UI_EASE_LINEAR = 0,
    ARGON_UI_EASE_IN = 1,
    ARGON_UI_EASE_OUT = 2,
    ARGON_UI_EASE_IN_OUT = 3
} argon_ui_easing;

/* Animations are deterministic and advance only when the host supplies elapsed time.
   Handles are process-local and must be destroyed when no longer needed. */
argon_ui_animation_handle argon_ui_animation_create(double from, double to,
                                                    double duration_ms, int32_t easing);
int64_t argon_ui_animation_retarget(argon_ui_animation_handle animation,
                                   double to, double duration_ms, int32_t easing);
double argon_ui_animation_value(argon_ui_animation_handle animation);
int64_t argon_ui_animation_running(argon_ui_animation_handle animation);
int64_t argon_ui_animation_advance(double delta_ms);
int64_t argon_ui_animation_cancel(argon_ui_animation_handle animation);
int64_t argon_ui_animation_destroy(argon_ui_animation_handle animation);

#ifdef __cplusplus
}
#endif
#endif
