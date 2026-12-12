#ifndef ARGON_UI_H
#define ARGON_UI_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int64_t argon_ui_handle;

typedef enum argon_ui_kind {
    ARGON_UI_VIEW = 0,
    ARGON_UI_HSTACK = 1,
    ARGON_UI_VSTACK = 2,
    ARGON_UI_TEXT = 3,
    ARGON_UI_BUTTON = 4,
    ARGON_UI_IMAGE = 5,
    ARGON_UI_SCROLL_VIEW = 6,
    ARGON_UI_TEXT_FIELD = 7,
    ARGON_UI_TOGGLE = 8,
    ARGON_UI_SLIDER = 9,
    ARGON_UI_MENU = 10,
    ARGON_UI_NAVIGATION_STACK = 11,
    ARGON_UI_GRID = 12,
    ARGON_UI_GEOMETRY_READER = 13,
    ARGON_UI_CIRCLE = 14,
    ARGON_UI_LINEAR_GRADIENT = 15,
    ARGON_UI_CANVAS = 16,
    ARGON_UI_PATH = 17
} argon_ui_kind;

typedef enum argon_ui_key {
    ARGON_UI_KEY_BACKSPACE = 8,
    ARGON_UI_KEY_TAB = 9,
    ARGON_UI_KEY_ENTER = 13,
    ARGON_UI_KEY_ESCAPE = 27,
    ARGON_UI_KEY_SPACE = 32
} argon_ui_key;

typedef enum argon_ui_command_kind {
    ARGON_UI_DRAW_RECT = 1,
    ARGON_UI_DRAW_TEXT = 2,
    ARGON_UI_DRAW_IMAGE = 3,
    ARGON_UI_DRAW_CIRCLE = 4,
    ARGON_UI_DRAW_LINEAR_GRADIENT = 5,
    ARGON_UI_DRAW_LINE = 6
} argon_ui_command_kind;

typedef struct argon_ui_command {
    int32_t kind;
    int32_t reserved;
    argon_ui_handle view;
    float x, y, width, height;
    uint32_t color;
    uint32_t secondary_color;
    float font_size;
    const char *text;
    int64_t image_id;
    float clip_x, clip_y, clip_width, clip_height;
} argon_ui_command;

typedef struct argon_ui_frame {
    float width;
    float height;
    uint32_t background;
} argon_ui_frame;

typedef struct argon_ui_renderer {
    void *user_data;
    void (*fill_rect)(void *user_data, float x, float y, float width, float height,
                      uint32_t argb, float clip_x, float clip_y, float clip_width, float clip_height);
    void (*draw_text)(void *user_data, const char *text, float x, float y,
                      float width, float height, float font_size, uint32_t rgba,
                      float clip_x, float clip_y, float clip_width, float clip_height);
    void (*draw_image)(void *user_data, int64_t image_id, float x, float y,
                       float width, float height, float clip_x, float clip_y,
                       float clip_width, float clip_height);
    void (*fill_circle)(void *user_data, float center_x, float center_y, float radius,
                        uint32_t argb, float clip_x, float clip_y, float clip_width, float clip_height);
    void (*fill_linear_gradient)(void *user_data, float x, float y, float width, float height,
                                 uint32_t start_argb, uint32_t end_argb,
                                 float clip_x, float clip_y, float clip_width, float clip_height);
    void (*draw_line)(void *user_data, float x1, float y1, float x2, float y2,
                      float line_width, uint32_t argb,
                      float clip_x, float clip_y, float clip_width, float clip_height);
} argon_ui_renderer;

/* A context owns its view tree and frame command buffer. Handles are context-local. */
argon_ui_handle argon_ui_create(void);
void argon_ui_destroy(argon_ui_handle context);
argon_ui_handle argon_ui_view_create(argon_ui_handle context, int64_t kind);
int64_t argon_ui_view_add(argon_ui_handle context, argon_ui_handle parent, argon_ui_handle child);
int64_t argon_ui_set_root(argon_ui_handle context, argon_ui_handle root);
int64_t argon_ui_set_text(argon_ui_handle context, argon_ui_handle view, const char *text);
int64_t argon_ui_set_accessibility_label(argon_ui_handle context, argon_ui_handle view, const char *label);
int64_t argon_ui_set_accessibility_hint(argon_ui_handle context, argon_ui_handle view, const char *hint);
int64_t argon_ui_set_accessibility_role(argon_ui_handle context, argon_ui_handle view, const char *role);
const char *argon_ui_accessibility_label(argon_ui_handle context, argon_ui_handle view);
const char *argon_ui_accessibility_hint(argon_ui_handle context, argon_ui_handle view);
const char *argon_ui_accessibility_role(argon_ui_handle context, argon_ui_handle view);
int64_t argon_ui_accessibility_child_count(argon_ui_handle context, argon_ui_handle view);
argon_ui_handle argon_ui_accessibility_child_at(argon_ui_handle context, argon_ui_handle view, int64_t index);
int64_t argon_ui_set_placeholder(argon_ui_handle context, argon_ui_handle view, const char *text);
int64_t argon_ui_set_image(argon_ui_handle context, argon_ui_handle view, int64_t image_id);
int64_t argon_ui_set_background(argon_ui_handle context, argon_ui_handle view, int64_t argb);
int64_t argon_ui_set_foreground(argon_ui_handle context, argon_ui_handle view, int64_t rgba);
int64_t argon_ui_set_font_size(argon_ui_handle context, argon_ui_handle view, double pixels);
int64_t argon_ui_set_padding(argon_ui_handle context, argon_ui_handle view, double top, double right, double bottom, double left);
int64_t argon_ui_set_spacing(argon_ui_handle context, argon_ui_handle view, double pixels);
int64_t argon_ui_set_frame(argon_ui_handle context, argon_ui_handle view, double width, double height);
int64_t argon_ui_set_flex(argon_ui_handle context, argon_ui_handle view, double flex);
int64_t argon_ui_set_grid_columns(argon_ui_handle context, argon_ui_handle view, int64_t columns);
int64_t argon_ui_navigation_pop(argon_ui_handle context, argon_ui_handle navigation);
int64_t argon_ui_navigation_depth(argon_ui_handle context, argon_ui_handle navigation);
int64_t argon_ui_present_sheet(argon_ui_handle context, argon_ui_handle sheet);
int64_t argon_ui_dismiss_sheet(argon_ui_handle context);
int64_t argon_ui_set_line_width(argon_ui_handle context, argon_ui_handle view, double pixels);
int64_t argon_ui_path_move_to(argon_ui_handle context, argon_ui_handle view, double x, double y);
int64_t argon_ui_path_line_to(argon_ui_handle context, argon_ui_handle view, double x, double y);
int64_t argon_ui_set_visible(argon_ui_handle context, argon_ui_handle view, bool visible);
int64_t argon_ui_set_action(argon_ui_handle context, argon_ui_handle view, int64_t action_id);
/* Numeric state slots support two-way Toggle (0/1) and Slider bindings. */
argon_ui_handle argon_ui_state_create(argon_ui_handle context, double initial_value);
int64_t argon_ui_state_set(argon_ui_handle context, argon_ui_handle state, double value);
double argon_ui_state_get(argon_ui_handle context, argon_ui_handle state);
int64_t argon_ui_bind_value(argon_ui_handle context, argon_ui_handle view, argon_ui_handle state);
argon_ui_handle argon_ui_text_state_create(argon_ui_handle context, const char *initial_value);
int64_t argon_ui_text_state_set(argon_ui_handle context, argon_ui_handle state, const char *value);
const char *argon_ui_text_state_get(argon_ui_handle context, argon_ui_handle state);
int64_t argon_ui_bind_text(argon_ui_handle context, argon_ui_handle view, argon_ui_handle state);
int64_t argon_ui_set_toggle(argon_ui_handle context, argon_ui_handle view, bool enabled);
int64_t argon_ui_get_toggle(argon_ui_handle context, argon_ui_handle view);
int64_t argon_ui_set_value(argon_ui_handle context, argon_ui_handle view, double value, double minimum, double maximum);
double argon_ui_get_value(argon_ui_handle context, argon_ui_handle view);
int64_t argon_ui_scroll_by(argon_ui_handle context, argon_ui_handle view, double delta_y);
argon_ui_handle argon_ui_pointer_down(argon_ui_handle context, double x, double y);
int64_t argon_ui_pointer_move(argon_ui_handle context, double x, double y);
int64_t argon_ui_text_input(argon_ui_handle context, const char *utf8_text);
int64_t argon_ui_text_backspace(argon_ui_handle context);
/* Keyboard focus traverses visible controls in tree order. */
argon_ui_handle argon_ui_focus_next(argon_ui_handle context, bool reverse);
argon_ui_handle argon_ui_focused_view(argon_ui_handle context);
/* Handles Tab, Enter, Space, Escape, and Backspace. Text arrives via text_input. */
int64_t argon_ui_key_down(argon_ui_handle context, int64_t key);
const char *argon_ui_text_value(argon_ui_handle context, argon_ui_handle view);
int64_t argon_ui_layout(argon_ui_handle context, double width, double height, int64_t background_argb);
int64_t argon_ui_command_count(argon_ui_handle context);
int64_t argon_ui_command_kind_at(argon_ui_handle context, int64_t index);
double argon_ui_command_number_at(argon_ui_handle context, int64_t index, int64_t field);
int64_t argon_ui_command_color_at(argon_ui_handle context, int64_t index);
const char *argon_ui_command_text_at(argon_ui_handle context, int64_t index);
int64_t argon_ui_command_image_at(argon_ui_handle context, int64_t index);
int64_t argon_ui_command_view_at(argon_ui_handle context, int64_t index);
int64_t argon_ui_command_get(argon_ui_handle context, int64_t index, argon_ui_command *out_command);
int64_t argon_ui_render(argon_ui_handle context, const argon_ui_renderer *renderer);
/* Returns the action ID of the topmost activated control, or zero. */
int64_t argon_ui_pointer_up(argon_ui_handle context, double x, double y);
int64_t argon_ui_view_bounds(argon_ui_handle context, argon_ui_handle view, float *x, float *y, float *width, float *height);

#ifdef __cplusplus
}
#endif
#endif
