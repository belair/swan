#ifndef SWAN_UI_H
#define SWAN_UI_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int64_t swan_ui_handle;

typedef enum swan_ui_kind {
    SWAN_UI_VIEW = 0,
    SWAN_UI_HSTACK = 1,
    SWAN_UI_VSTACK = 2,
    SWAN_UI_TEXT = 3,
    SWAN_UI_BUTTON = 4,
    SWAN_UI_IMAGE = 5,
    SWAN_UI_SCROLL_VIEW = 6,
    SWAN_UI_TEXT_FIELD = 7,
    SWAN_UI_TOGGLE = 8,
    SWAN_UI_SLIDER = 9,
    SWAN_UI_MENU = 10,
    SWAN_UI_NAVIGATION_STACK = 11,
    SWAN_UI_GRID = 12,
    SWAN_UI_GEOMETRY_READER = 13,
    SWAN_UI_CIRCLE = 14,
    SWAN_UI_LINEAR_GRADIENT = 15,
    SWAN_UI_CANVAS = 16,
    SWAN_UI_PATH = 17
} swan_ui_kind;

typedef enum swan_ui_key {
    SWAN_UI_KEY_BACKSPACE = 8,
    SWAN_UI_KEY_TAB = 9,
    SWAN_UI_KEY_ENTER = 13,
    SWAN_UI_KEY_ESCAPE = 27,
    SWAN_UI_KEY_SPACE = 32
} swan_ui_key;

typedef enum swan_ui_command_kind {
    SWAN_UI_DRAW_RECT = 1,
    SWAN_UI_DRAW_TEXT = 2,
    SWAN_UI_DRAW_IMAGE = 3,
    SWAN_UI_DRAW_CIRCLE = 4,
    SWAN_UI_DRAW_LINEAR_GRADIENT = 5,
    SWAN_UI_DRAW_LINE = 6
} swan_ui_command_kind;

typedef struct swan_ui_command {
    int32_t kind;
    int32_t reserved;
    swan_ui_handle view;
    float x, y, width, height;
    uint32_t color;
    uint32_t secondary_color;
    float font_size;
    const char *text;
    int64_t image_id;
    float clip_x, clip_y, clip_width, clip_height;
} swan_ui_command;

typedef struct swan_ui_frame {
    float width;
    float height;
    uint32_t background;
} swan_ui_frame;

typedef struct swan_ui_renderer {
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
} swan_ui_renderer;

/* A context owns its view tree and frame command buffer. Handles are context-local. */
swan_ui_handle swan_ui_create(void);
void swan_ui_destroy(swan_ui_handle context);
swan_ui_handle swan_ui_view_create(swan_ui_handle context, int64_t kind);
int64_t swan_ui_view_add(swan_ui_handle context, swan_ui_handle parent, swan_ui_handle child);
int64_t swan_ui_set_root(swan_ui_handle context, swan_ui_handle root);
int64_t swan_ui_set_text(swan_ui_handle context, swan_ui_handle view, const char *text);
int64_t swan_ui_set_accessibility_label(swan_ui_handle context, swan_ui_handle view, const char *label);
int64_t swan_ui_set_accessibility_hint(swan_ui_handle context, swan_ui_handle view, const char *hint);
int64_t swan_ui_set_accessibility_role(swan_ui_handle context, swan_ui_handle view, const char *role);
const char *swan_ui_accessibility_label(swan_ui_handle context, swan_ui_handle view);
const char *swan_ui_accessibility_hint(swan_ui_handle context, swan_ui_handle view);
const char *swan_ui_accessibility_role(swan_ui_handle context, swan_ui_handle view);
int64_t swan_ui_accessibility_child_count(swan_ui_handle context, swan_ui_handle view);
swan_ui_handle swan_ui_accessibility_child_at(swan_ui_handle context, swan_ui_handle view, int64_t index);
int64_t swan_ui_set_placeholder(swan_ui_handle context, swan_ui_handle view, const char *text);
int64_t swan_ui_set_image(swan_ui_handle context, swan_ui_handle view, int64_t image_id);
int64_t swan_ui_set_background(swan_ui_handle context, swan_ui_handle view, int64_t argb);
int64_t swan_ui_set_foreground(swan_ui_handle context, swan_ui_handle view, int64_t rgba);
int64_t swan_ui_set_font_size(swan_ui_handle context, swan_ui_handle view, double pixels);
int64_t swan_ui_set_padding(swan_ui_handle context, swan_ui_handle view, double top, double right, double bottom, double left);
int64_t swan_ui_set_spacing(swan_ui_handle context, swan_ui_handle view, double pixels);
int64_t swan_ui_set_frame(swan_ui_handle context, swan_ui_handle view, double width, double height);
int64_t swan_ui_set_flex(swan_ui_handle context, swan_ui_handle view, double flex);
int64_t swan_ui_set_grid_columns(swan_ui_handle context, swan_ui_handle view, int64_t columns);
int64_t swan_ui_navigation_pop(swan_ui_handle context, swan_ui_handle navigation);
int64_t swan_ui_navigation_depth(swan_ui_handle context, swan_ui_handle navigation);
int64_t swan_ui_present_sheet(swan_ui_handle context, swan_ui_handle sheet);
int64_t swan_ui_dismiss_sheet(swan_ui_handle context);
int64_t swan_ui_set_line_width(swan_ui_handle context, swan_ui_handle view, double pixels);
int64_t swan_ui_path_move_to(swan_ui_handle context, swan_ui_handle view, double x, double y);
int64_t swan_ui_path_line_to(swan_ui_handle context, swan_ui_handle view, double x, double y);
int64_t swan_ui_set_visible(swan_ui_handle context, swan_ui_handle view, bool visible);
int64_t swan_ui_set_action(swan_ui_handle context, swan_ui_handle view, int64_t action_id);
/* Numeric state slots support two-way Toggle (0/1) and Slider bindings. */
swan_ui_handle swan_ui_state_create(swan_ui_handle context, double initial_value);
int64_t swan_ui_state_set(swan_ui_handle context, swan_ui_handle state, double value);
double swan_ui_state_get(swan_ui_handle context, swan_ui_handle state);
int64_t swan_ui_bind_value(swan_ui_handle context, swan_ui_handle view, swan_ui_handle state);
swan_ui_handle swan_ui_text_state_create(swan_ui_handle context, const char *initial_value);
int64_t swan_ui_text_state_set(swan_ui_handle context, swan_ui_handle state, const char *value);
const char *swan_ui_text_state_get(swan_ui_handle context, swan_ui_handle state);
int64_t swan_ui_bind_text(swan_ui_handle context, swan_ui_handle view, swan_ui_handle state);
int64_t swan_ui_set_toggle(swan_ui_handle context, swan_ui_handle view, bool enabled);
int64_t swan_ui_get_toggle(swan_ui_handle context, swan_ui_handle view);
int64_t swan_ui_set_value(swan_ui_handle context, swan_ui_handle view, double value, double minimum, double maximum);
double swan_ui_get_value(swan_ui_handle context, swan_ui_handle view);
int64_t swan_ui_scroll_by(swan_ui_handle context, swan_ui_handle view, double delta_y);
swan_ui_handle swan_ui_pointer_down(swan_ui_handle context, double x, double y);
int64_t swan_ui_pointer_move(swan_ui_handle context, double x, double y);
int64_t swan_ui_text_input(swan_ui_handle context, const char *utf8_text);
int64_t swan_ui_text_backspace(swan_ui_handle context);
/* Keyboard focus traverses visible controls in tree order. */
swan_ui_handle swan_ui_focus_next(swan_ui_handle context, bool reverse);
swan_ui_handle swan_ui_focused_view(swan_ui_handle context);
/* Handles Tab, Enter, Space, Escape, and Backspace. Text arrives via text_input. */
int64_t swan_ui_key_down(swan_ui_handle context, int64_t key);
const char *swan_ui_text_value(swan_ui_handle context, swan_ui_handle view);
int64_t swan_ui_layout(swan_ui_handle context, double width, double height, int64_t background_argb);
int64_t swan_ui_command_count(swan_ui_handle context);
int64_t swan_ui_command_kind_at(swan_ui_handle context, int64_t index);
double swan_ui_command_number_at(swan_ui_handle context, int64_t index, int64_t field);
int64_t swan_ui_command_color_at(swan_ui_handle context, int64_t index);
const char *swan_ui_command_text_at(swan_ui_handle context, int64_t index);
int64_t swan_ui_command_image_at(swan_ui_handle context, int64_t index);
int64_t swan_ui_command_view_at(swan_ui_handle context, int64_t index);
int64_t swan_ui_command_get(swan_ui_handle context, int64_t index, swan_ui_command *out_command);
int64_t swan_ui_render(swan_ui_handle context, const swan_ui_renderer *renderer);
/* Returns the action ID of the topmost activated control, or zero. */
int64_t swan_ui_pointer_up(swan_ui_handle context, double x, double y);
int64_t swan_ui_view_bounds(swan_ui_handle context, swan_ui_handle view, float *x, float *y, float *width, float *height);

#ifdef __cplusplus
}
#endif
#endif
