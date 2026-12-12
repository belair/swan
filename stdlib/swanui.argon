# SwanUI native interface library
# Import with: import swanui

# Stable view kinds shared with runtime/include/swan/ui.h

extern fn swan_ui_animation_create(start_value Float, to Float, duration_ms Float, easing Int) -> Int
extern fn swan_ui_animation_retarget(animation Int, to Float, duration_ms Float, easing Int) -> Int
extern fn swan_ui_animation_value(animation Int) -> Float
extern fn swan_ui_animation_running(animation Int) -> Int
extern fn swan_ui_animation_advance(delta_ms Float) -> Int
extern fn swan_ui_animation_cancel(animation Int) -> Int
extern fn swan_ui_animation_destroy(animation Int) -> Int

# Easing constants: 0 linear, 1 ease-in, 2 ease-out, 3 ease-in-out

# Runtime ABI declarations. Handles are context-local opaque integers.
extern fn swan_ui_create() -> Int
extern fn swan_ui_destroy(context Int) -> Void
extern fn swan_ui_view_create(context Int, kind Int) -> Int
extern fn swan_ui_view_add(context Int, parent Int, child Int) -> Int
extern fn swan_ui_set_root(context Int, root_view Int) -> Int
extern fn swan_ui_set_text(context Int, view Int, value String) -> Int
extern fn swan_ui_set_accessibility_label(context Int, view Int, label String) -> Int
extern fn swan_ui_set_accessibility_hint(context Int, view Int, hint String) -> Int
extern fn swan_ui_set_accessibility_role(context Int, view Int, role String) -> Int
extern fn swan_ui_accessibility_label(context Int, view Int) -> String
extern fn swan_ui_accessibility_hint(context Int, view Int) -> String
extern fn swan_ui_accessibility_role(context Int, view Int) -> String
extern fn swan_ui_accessibility_child_count(context Int, view Int) -> Int
extern fn swan_ui_accessibility_child_at(context Int, view Int, index Int) -> Int
extern fn swan_ui_set_placeholder(context Int, view Int, value String) -> Int
extern fn swan_ui_set_image(context Int, view Int, image_id Int) -> Int
extern fn swan_ui_set_background(context Int, view Int, rgba Int) -> Int
extern fn swan_ui_set_foreground(context Int, view Int, rgba Int) -> Int
extern fn swan_ui_set_font_size(context Int, view Int, pixels Float) -> Int
extern fn swan_ui_set_padding(context Int, view Int, top Float, right Float, bottom Float, left Float) -> Int
extern fn swan_ui_set_spacing(context Int, view Int, pixels Float) -> Int
extern fn swan_ui_set_frame(context Int, view Int, width Float, height Float) -> Int
extern fn swan_ui_set_flex(context Int, view Int, weight Float) -> Int
extern fn swan_ui_set_grid_columns(context Int, view Int, columns Int) -> Int
extern fn swan_ui_navigation_pop(context Int, navigation Int) -> Int
extern fn swan_ui_navigation_depth(context Int, navigation Int) -> Int
extern fn swan_ui_present_sheet(context Int, sheet Int) -> Int
extern fn swan_ui_dismiss_sheet(context Int) -> Int
extern fn swan_ui_set_line_width(context Int, view Int, pixels Float) -> Int
extern fn swan_ui_path_move_to(context Int, view Int, x Float, y Float) -> Int
extern fn swan_ui_path_line_to(context Int, view Int, x Float, y Float) -> Int
extern fn swan_ui_set_visible(context Int, view Int, visible Bool) -> Int
extern fn swan_ui_set_action(context Int, view Int, action_id Int) -> Int
extern fn swan_ui_state_create(context Int, initial Float) -> Int
extern fn swan_ui_state_set(context Int, state Int, value Float) -> Int
extern fn swan_ui_state_get(context Int, state Int) -> Float
extern fn swan_ui_bind_value(context Int, view Int, state Int) -> Int
extern fn swan_ui_text_state_create(context Int, initial_value String) -> Int
extern fn swan_ui_text_state_set(context Int, state Int, value String) -> Int
extern fn swan_ui_text_state_get(context Int, state Int) -> String
extern fn swan_ui_bind_text(context Int, view Int, state Int) -> Int
extern fn swan_ui_set_toggle(context Int, view Int, enabled Bool) -> Int
extern fn swan_ui_get_toggle(context Int, view Int) -> Int
extern fn swan_ui_set_value(context Int, view Int, value Float, minimum Float, maximum Float) -> Int
extern fn swan_ui_get_value(context Int, view Int) -> Float
extern fn swan_ui_scroll_by(context Int, view Int, delta_y Float) -> Int
extern fn swan_ui_pointer_down(context Int, x Float, y Float) -> Int
extern fn swan_ui_pointer_move(context Int, x Float, y Float) -> Int
extern fn swan_ui_text_input(context Int, value String) -> Int
extern fn swan_ui_text_backspace(context Int) -> Int
extern fn swan_ui_focus_next(context Int, reverse Bool) -> Int
extern fn swan_ui_focused_view(context Int) -> Int
extern fn swan_ui_key_down(context Int, key Int) -> Int
extern fn swan_ui_text_value(context Int, view Int) -> String
extern fn swan_ui_layout(context Int, width Float, height Float, background Int) -> Int
extern fn swan_ui_command_count(context Int) -> Int
extern fn swan_ui_command_kind_at(context Int, index Int) -> Int
extern fn swan_ui_command_number_at(context Int, index Int, field Int) -> Float
extern fn swan_ui_command_color_at(context Int, index Int) -> Int
extern fn swan_ui_command_text_at(context Int, index Int) -> String
extern fn swan_ui_command_image_at(context Int, index Int) -> Int
extern fn swan_ui_command_view_at(context Int, index Int) -> Int
extern fn swan_ui_pointer_up(context Int, x Float, y Float) -> Int

fn animate(start_value Float, to Float, duration_ms Float, easing Int) -> Int
    return swan_ui_animation_create(start_value, to, duration_ms, easing)

fn animate_to(animation Int, to Float, duration_ms Float, easing Int) -> Int
    return swan_ui_animation_retarget(animation, to, duration_ms, easing)

fn animation_value(animation Int) -> Float
    return swan_ui_animation_value(animation)

fn animation_running(animation Int) -> Bool
    return swan_ui_animation_running(animation) == 1

fn advance_animations(delta_ms Float) -> Int
    return swan_ui_animation_advance(delta_ms)

fn cancel_animation(animation Int) -> Int
    return swan_ui_animation_cancel(animation)

fn destroy_animation(animation Int) -> Int
    return swan_ui_animation_destroy(animation)

fn create_context() -> Int
    return swan_ui_create()

fn destroy_context(context Int) -> Int
    swan_ui_destroy(context)
    return 0

fn view(context Int) -> Int
    return swan_ui_view_create(context, 0)

fn hstack(context Int) -> Int
    return swan_ui_view_create(context, 1)

fn vstack(context Int) -> Int
    return swan_ui_view_create(context, 2)

fn grid(context Int, columns Int) -> Int
    let node Int = swan_ui_view_create(context, 12)
    swan_ui_set_grid_columns(context, node, columns)
    return node

fn geometryreader(context Int) -> Int
    return swan_ui_view_create(context, 13)

fn canvas(context Int) -> Int
    return swan_ui_view_create(context, 16)

fn path(context Int, argb Int, line_pixels Float) -> Int
    let node Int = swan_ui_view_create(context, 17)
    swan_ui_set_foreground(context, node, argb)
    swan_ui_set_line_width(context, node, line_pixels)
    return node

fn path_move_to(context Int, node Int, x Float, y Float) -> Int
    return swan_ui_path_move_to(context, node, x, y)

fn path_line_to(context Int, node Int, x Float, y Float) -> Int
    return swan_ui_path_line_to(context, node, x, y)

fn circle(context Int, argb Int) -> Int
    let node Int = swan_ui_view_create(context, 14)
    swan_ui_set_background(context, node, argb)
    return node

fn lineargradient(context Int, start_argb Int, end_argb Int) -> Int
    let node Int = swan_ui_view_create(context, 15)
    swan_ui_set_background(context, node, start_argb)
    swan_ui_set_foreground(context, node, end_argb)
    return node

fn text(context Int, value String) -> Int
    let node Int = swan_ui_view_create(context, 3)
    swan_ui_set_text(context, node, value)
    return node

fn button(context Int, title String, action_id Int) -> Int
    let node Int = swan_ui_view_create(context, 4)
    swan_ui_set_text(context, node, title)
    swan_ui_set_action(context, node, action_id)
    return node

fn image(context Int, image_id Int) -> Int
    let node Int = swan_ui_view_create(context, 5)
    swan_ui_set_image(context, node, image_id)
    return node

fn scrollview(context Int) -> Int
    return swan_ui_view_create(context, 6)

fn list(context Int) -> Int
    return swan_ui_view_create(context, 6)

fn textfield(context Int, placeholder String) -> Int
    let node Int = swan_ui_view_create(context, 7)
    swan_ui_set_placeholder(context, node, placeholder)
    return node

fn toggle(context Int, title String, enabled Bool, action_id Int) -> Int
    let node Int = swan_ui_view_create(context, 8)
    swan_ui_set_text(context, node, title)
    swan_ui_set_toggle(context, node, enabled)
    swan_ui_set_action(context, node, action_id)
    return node

fn slider(context Int, value Float, minimum Float, maximum Float) -> Int
    let node Int = swan_ui_view_create(context, 9)
    swan_ui_set_value(context, node, value, minimum, maximum)
    return node

fn menu(context Int) -> Int
    return swan_ui_view_create(context, 10)

fn set_action(context Int, node Int, action_id Int) -> Int
    return swan_ui_set_action(context, node, action_id)

fn navigationstack(context Int) -> Int
    return swan_ui_view_create(context, 11)

fn navigation_pop(context Int, node Int) -> Int
    return swan_ui_navigation_pop(context, node)

fn navigation_depth(context Int, node Int) -> Int
    return swan_ui_navigation_depth(context, node)

fn sheet(context Int) -> Int
    return swan_ui_view_create(context, 0)

fn present_sheet(context Int, node Int) -> Int
    return swan_ui_present_sheet(context, node)

fn dismiss_sheet(context Int) -> Int
    return swan_ui_dismiss_sheet(context)

fn add(context Int, parent Int, child Int) -> Int
    return swan_ui_view_add(context, parent, child)

fn set_root(context Int, node Int) -> Int
    return swan_ui_set_root(context, node)

fn padding(context Int, node Int, top Float, right Float, bottom Float, left Float) -> Int
    return swan_ui_set_padding(context, node, top, right, bottom, left)

fn spacing(context Int, node Int, pixels Float) -> Int
    return swan_ui_set_spacing(context, node, pixels)

fn frame(context Int, node Int, width Float, height Float) -> Int
    return swan_ui_set_frame(context, node, width, height)

fn flex(context Int, node Int, weight Float) -> Int
    return swan_ui_set_flex(context, node, weight)

fn background(context Int, node Int, rgba Int) -> Int
    return swan_ui_set_background(context, node, rgba)

fn foreground(context Int, node Int, rgba Int) -> Int
    return swan_ui_set_foreground(context, node, rgba)

fn color(context Int, node Int, rgba Int) -> Int
    return swan_ui_set_foreground(context, node, rgba)

fn font(context Int, node Int, pixels Float) -> Int
    return swan_ui_set_font_size(context, node, pixels)

fn visible(context Int, node Int, enabled Bool) -> Int
    return swan_ui_set_visible(context, node, enabled)

fn render(context Int, width Float, height Float, background_rgba Int) -> Int
    return swan_ui_layout(context, width, height, background_rgba)

fn dispatch_pointer_down(context Int, x Float, y Float) -> Int
    return swan_ui_pointer_down(context, x, y)

fn dispatch_pointer_move(context Int, x Float, y Float) -> Int
    return swan_ui_pointer_move(context, x, y)

fn dispatch_pointer_up(context Int, x Float, y Float) -> Int
    return swan_ui_pointer_up(context, x, y)

fn type_text(context Int, value String) -> Int
    return swan_ui_text_input(context, value)

fn backspace(context Int) -> Int
    return swan_ui_text_backspace(context)

fn text_value(context Int, node Int) -> String
    return swan_ui_text_value(context, node)

fn scroll_by(context Int, node Int, delta_y Float) -> Int
    return swan_ui_scroll_by(context, node, delta_y)

fn toggle_value(context Int, node Int) -> Bool
    return swan_ui_get_toggle(context, node) == 1

fn slider_value(context Int, node Int) -> Float
    return swan_ui_get_value(context, node)

fn focus_next(context Int, reverse Bool) -> Int
    return swan_ui_focus_next(context, reverse)

fn focused_view(context Int) -> Int
    return swan_ui_focused_view(context)

fn key_down(context Int, key Int) -> Int
    return swan_ui_key_down(context, key)

fn accessibility_label(context Int, node Int, label String) -> Int
    return swan_ui_set_accessibility_label(context, node, label)

fn accessibility_hint(context Int, node Int, hint String) -> Int
    return swan_ui_set_accessibility_hint(context, node, hint)

fn accessibility_role(context Int, node Int, role String) -> Int
    return swan_ui_set_accessibility_role(context, node, role)

fn accessible_label(context Int, node Int) -> String
    return swan_ui_accessibility_label(context, node)

fn accessible_hint(context Int, node Int) -> String
    return swan_ui_accessibility_hint(context, node)

fn accessible_role(context Int, node Int) -> String
    return swan_ui_accessibility_role(context, node)

fn accessibility_child_count(context Int, node Int) -> Int
    return swan_ui_accessibility_child_count(context, node)

fn accessibility_child_at(context Int, node Int, index Int) -> Int
    return swan_ui_accessibility_child_at(context, node, index)

fn state(context Int, initial Float) -> Int
    return swan_ui_state_create(context, initial)

fn state_set(context Int, state_handle Int, value Float) -> Int
    return swan_ui_state_set(context, state_handle, value)

fn state_get(context Int, state_handle Int) -> Float
    return swan_ui_state_get(context, state_handle)

fn bind(context Int, node Int, state_handle Int) -> Int
    return swan_ui_bind_value(context, node, state_handle)

fn text_state(context Int, initial_value String) -> Int
    return swan_ui_text_state_create(context, initial_value)

fn text_state_set(context Int, state_handle Int, value String) -> Int
    return swan_ui_text_state_set(context, state_handle, value)

fn text_state_get(context Int, state_handle Int) -> String
    return swan_ui_text_state_get(context, state_handle)

fn bind_text(context Int, node Int, state_handle Int) -> Int
    return swan_ui_bind_text(context, node, state_handle)
