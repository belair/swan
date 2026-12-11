# SwanUI

SwanUI is Swan's native, backend-independent UI runtime for OS user-interface processes.
It has no browser, DOM, JavaScript, or reference-counting dependency. The current runtime
uses C++ standard-library containers and allocation, so it is intended for a user-space
GUI process or a hosted runtime, not direct use inside a freestanding kernel.

## Architecture

- `stdlib/swanui.swan`: Swan module and component constructors.
- `runtime/include/swan/ui.h`: stable C ABI for OS integration.
- `runtime/src/ui.cpp`: view tree, intrinsic sizing, stack layout, scroll offsets,
  hit testing, input state, and draw-command generation.
- The OS provides a renderer and translates hardware input into SwanUI calls.

## Implemented components

| Component | Current behavior |
|---|---|
| View | Generic container and styling |
| VStack / HStack | Vertical and horizontal stack layout |
| Text | Intrinsic text bounds, draw command, and accessible text role |
| Button | Hit testing, keyboard focus, action dispatch, and accessible button role |
| Image | Image-ID draw command |
| ScrollView / List | Vertical content layout, bounded scroll offset and clip rectangle |
| TextField | Pointer/keyboard focus, UTF-8 text insertion and backspace |
| Toggle | Boolean state, click-to-toggle, and two-way numeric state binding |
| Slider | Numeric value/range storage, continuous pointer-drag updates, and two-way state binding |
| Menu | Container node with action ID support |
| Sheet | Centered modal overlay with dimmed backdrop, input capture, present, and dismiss |
| NavigationStack | Page stack with push-on-add, active-page rendering, depth, and pop |
| Grid | Row-major grid with configurable column count |
| GeometryReader | Flexible container that fills its assigned bounds |
| Circle | Native circle draw command |
| Canvas | Container for custom drawing primitives |
| Path | Polyline with configurable stroke color and width |
| LinearGradient | Native gradient draw command with configurable start and end colors |

Slider values update continuously during pointer movement. Keyboard focus traverses visible controls in tree order and wraps; Tab advances, Enter/Space activates the focused control, Escape dismisses a sheet, and Backspace edits the focused text field. The host sends text through the UTF-8 input API. Menu presentation remains
application-managed. Sheet presentation is modal and blocks pointer input from reaching the
underlying view tree. The native animation scheduler is implemented as a deterministic scalar primitive; view-property
transitions and declarative animation modifiers are not yet wired into the view tree. Observed
objects, environment/query propagation, and tap/view macros are also not implemented yet.
Text shaping, font rasterization, and image decoding are pending. Focused controls receive a visible blue outline. Accessibility metadata (label, hint, role) and visible-child traversal are exposed to the OS accessibility bridge; speech output and platform-specific accessibility integration remain host responsibilities.

## Reactive state integration

Create a numeric state slot with `swanui.state(context, initialValue)`, then bind a Toggle or
Slider with `swanui.bind(context, control, state)`. UI interactions write back to the slot;
calling `state_set` updates every bound control. Toggle values are represented as 0 or 1.
Slider values are clamped to their configured range. TextField supports string state through
`text_state`, `text_state_set`, `text_state_get`, and `bind_text`; edits and external updates
synchronize in both directions. State handles are context-local.

## Animation scheduler

Create an animation with `swanui.animate(from, to, durationMs, easing)`. Easing values are
0 (linear), 1 (ease-in), 2 (ease-out), and 3 (ease-in-out). The OS event loop advances all
active animations with `swanui.advance_animations(deltaMs)` and reads values with
`animation_value`. Retargeting begins at the currently sampled value, so it does not jump.
Zero-duration animations complete immediately. The scheduler owns no timer or thread; the host
controls frame cadence and applies sampled values to view properties. Destroy handles when done.

## Accessibility integration

The host can enumerate visible children with `swan_ui_accessibility_child_count` and
`swan_ui_accessibility_child_at`. Each node exposes a label (explicit label, then text, then
placeholder fallback), hint, and role. Roles are inferred from common control kinds and can be
overridden. The OS accessibility bridge should map these values to its native accessibility
tree and provide speech, braille, and assistive-technology integration.

## Rendering integration

Call `swan_ui_layout(context, width, height, background)` after a resize or state change.
Then either inspect the command buffer with `swan_ui_command_get` or provide a
`swan_ui_renderer` callback table to `swan_ui_render`.

The OS renderer implements:
- `fill_rect`: rasterize a rectangle into the framebuffer or GPU target.
- `draw_text`: rasterize text using the OS font subsystem.
- `draw_image`: resolve an image ID through the OS image resource manager.
- `fill_circle`: rasterize a circle using its center and radius.
- `fill_linear_gradient`: rasterize a rectangle with the supplied start and end colors.
- `draw_line`: rasterize a stroked line segment; Path emits one command per segment.

Colors use packed 0xAARRGGBB integers. Every callback receives a clip rectangle. A renderer must intersect drawing with this
rectangle to honor ScrollView clipping. Circle and LinearGradient use dedicated callbacks.
The UI library does not assume a framebuffer
pixel format or own the OS graphics device.

## Input integration

- Call `swan_ui_pointer_down` with pointer coordinates; it returns the focused TextField
  handle or zero. The pressed control is captured until pointer-up.
- Send text through `swan_ui_text_input`; send Backspace through `swan_ui_text_backspace`.
- Call `swan_ui_pointer_move` while the pointer is held to continuously update a Slider.
- Call `swan_ui_pointer_up` to complete the interaction. It activates only the control pressed
  at pointer-down and released inside its bounds; Toggle state changes on activation.
- Read Toggle and Slider values with their getters.
- Call `swan_ui_scroll_by` for wheel/touch scroll deltas.

## Minimal Swan usage

```swan
import swanui

fn main()
    let context Int = swanui.create_context()
    let rootView Int = swanui.vstack(context)
    let title Int = swanui.text(context, "Swan OS")
    let launch Int = swanui.button(context, "Launch", 1)
    swanui.add(context, rootView, title)
    swanui.add(context, rootView, launch)
    swanui.set_root(context, rootView)
    swanui.render(context, 1280.0, 720.0, 4279244832)
    swanui.destroy_context(context)
```

## Build

CMake builds `swan_ui_runtime` and `swan_ui_runtime_tests`. The public header is installed
under `include/swan/ui.h`, and the Swan module is installed with the standard library.
