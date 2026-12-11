# SwanUI

SwanUI is Swan's native, backend-independent UI layer for operating-system interfaces.
It does not depend on a browser, DOM, JavaScript, window server, or reference counting.

## Architecture

- `stdlib/swanui.swan`: Swan-facing component and layout API.
- `runtime/include/swan/ui.h`: stable C ABI used by the compiler/runtime and OS platform adapter.
- `runtime/src/ui.cpp`: view tree, deterministic layout, draw-command generation, and pointer hit testing.
- The OS supplies a framebuffer/GPU renderer and translates hardware input into SwanUI events.

The runtime deliberately emits draw commands instead of talking directly to a graphics device.
This keeps the UI library usable with a boot framebuffer first and a GPU compositor later.

## First implementation

Supported view kinds: `View`, `HStack`, `VStack`, `Text`, `Button`, `Image`, and `ScrollView`.
Supported properties: background/foreground RGBA colors, text, font size, padding, spacing,
fixed frame, flex weight, visibility, image IDs, and action IDs.
The layout engine performs horizontal/vertical flex distribution. Pointer-up hit testing
returns an action ID; the application dispatches that ID to its Swan event handler.

Colors are packed RGBA values in a 32-bit integer. View handles are opaque, context-local
integers. The context owns all nodes and command data; destroy the context to release it.

## Minimal C ABI usage

1. Create a context.
2. Create views and attach children.
3. Set the root.
4. Call `swan_ui_layout` for the current framebuffer dimensions.
5. Iterate `swan_ui_command_count` / `swan_ui_command_get` and draw each command.
6. Pass pointer-up coordinates to `swan_ui_pointer_up` and dispatch a nonzero action ID.

The C ABI is intentionally small and suitable for a kernel-owned platform adapter. The current
implementation does not yet include text shaping, font rasterization, clipping/scroll physics,
keyboard focus, accessibility semantics, GPU acceleration, or a window manager. Those belong
in subsequent platform/runtime milestones and are not silently emulated here.
