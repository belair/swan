#include "swan/ui_animation.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace {
struct Animation {
    double from{};
    double to{};
    double value{};
    double duration{};
    double elapsed{};
    int32_t easing{SWAN_UI_EASE_LINEAR};
    bool running{};
};
std::unordered_map<swan_ui_animation_handle, Animation> animations;
swan_ui_animation_handle nextAnimation{1};

bool validEasing(int32_t easing) {
    return easing >= SWAN_UI_EASE_LINEAR && easing <= SWAN_UI_EASE_IN_OUT;
}
double curve(double t, int32_t easing) {
    t = std::clamp(t, 0.0, 1.0);
    switch (easing) {
        case SWAN_UI_EASE_IN: return t * t;
        case SWAN_UI_EASE_OUT: return 1.0 - (1.0 - t) * (1.0 - t);
        case SWAN_UI_EASE_IN_OUT:
            return t < 0.5 ? 2.0 * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 2.0) / 2.0;
        default: return t;
    }
}
void sample(Animation &a) {
    if (!a.running) return;
    const double progress = a.duration <= 0.0 ? 1.0 : a.elapsed / a.duration;
    if (progress >= 1.0) {
        a.value = a.to;
        a.elapsed = a.duration;
        a.running = false;
        return;
    }
    const double eased = curve(progress, a.easing);
    a.value = a.from + (a.to - a.from) * eased;
}
}

extern "C" {
swan_ui_animation_handle swan_ui_animation_create(double from, double to,
                                                    double duration_ms, int32_t easing) {
    if (!std::isfinite(from) || !std::isfinite(to) ||
        !std::isfinite(duration_ms) || duration_ms < 0.0 || !validEasing(easing))
        return 0;
    const auto id = nextAnimation++;
    Animation a;
    a.from = from;
    a.to = to;
    a.value = from;
    a.duration = duration_ms;
    a.easing = easing;
    a.running = duration_ms > 0.0 && from != to;
    if (!a.running) a.value = to;
    animations.emplace(id, a);
    return id;
}

int64_t swan_ui_animation_retarget(swan_ui_animation_handle id, double to,
                                   double duration_ms, int32_t easing) {
    auto it = animations.find(id);
    if (it == animations.end() || !std::isfinite(to) ||
        !std::isfinite(duration_ms) || duration_ms < 0.0 || !validEasing(easing))
        return 0;
    Animation &a = it->second;
    a.from = a.value;
    a.to = to;
    a.duration = duration_ms;
    a.elapsed = 0.0;
    a.easing = easing;
    a.running = duration_ms > 0.0 && a.from != to;
    if (!a.running) a.value = to;
    return 1;
}

double swan_ui_animation_value(swan_ui_animation_handle id) {
    auto it = animations.find(id);
    return it == animations.end() ? 0.0 : it->second.value;
}

int64_t swan_ui_animation_running(swan_ui_animation_handle id) {
    auto it = animations.find(id);
    return it != animations.end() && it->second.running ? 1 : 0;
}

int64_t swan_ui_animation_advance(double delta_ms) {
    if (!std::isfinite(delta_ms) || delta_ms < 0.0) return 0;
    for (auto &entry : animations) {
        Animation &a = entry.second;
        if (!a.running) continue;
        a.elapsed = std::min(a.duration, a.elapsed + delta_ms);
        sample(a);
    }
    return 1;
}

int64_t swan_ui_animation_cancel(swan_ui_animation_handle id) {
    auto it = animations.find(id);
    if (it == animations.end()) return 0;
    it->second.running = false;
    it->second.from = it->second.value;
    it->second.to = it->second.value;
    return 1;
}

int64_t swan_ui_animation_destroy(swan_ui_animation_handle id) {
    return animations.erase(id) == 1 ? 1 : 0;
}
}
