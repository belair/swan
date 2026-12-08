# SwanUI

SwanUI is Swan's declarative UI description library. It builds immutable,
composable View values that describe a user interface.

## Quick start

    from swanui import View, State, Binding, ObservedObject, Environment, Query, Bindable, Event, makeView, text, button, list, navigationstack, scrollview, textfield, menu, canvas, padding, frame, imageid, background, font, color, animation, sheet, state, binding, observedobject, environment, query, bindable, event, vstack, hstack, grid, geometryreader, layout, circle, path, lineargradient, view, tap, drag, magnify, hold

    fn main()
        let content = vstack([
            text("Welcome"),
            button("Continue", "continue")
        ], 12.0)
        let screen = navigationstack(background(padding(content, 16.0), "#202124"))

## Components

| API | Purpose |
|---|---|
| text(value) | Text node |
| button(title, action = "") | Button node with an optional action identifier |
| list(items) | List container |
| navigationstack(root) | Navigation root |
| scrollview(content) | Scrollable content container |
| textfield(placeholder, value = "") | Text input description |
| menu(items) | Menu container |
| canvas(content) | Drawing surface description |
| imageid(identifier) | Image reference by asset identifier |
| sheet(content, presented) | Presented-sheet composition |

## Modifiers

- padding(view, amount)
- frame(view, width, height)
- background(view, colorName)
- color(view, colorName)
- font(view, name, size)
- animation(view, duration)

Modifiers return a new View; the original value is unchanged.

## Layout and drawing

- vstack(children, spacing = 0)
- hstack(children, spacing = 0)
- grid(children, columns)
- geometryreader(width, height)
- layout(content, mode)
- circle(radius)
- path(data)
- lineargradient(startColor, endColor)

## State and data descriptors

The language recognizes these property-wrapper spellings as calls:

    let count = #state("0")
    let countBinding = #binding(count)
    let model = #observedobject("session")
    let theme = #environment("theme", "dark")
    let users = #query("users")
    let selection = #bindable("selection")
    let changed = #event("changed")

The first portable implementation stores string values and identifiers. It
does not yet provide typed reactive storage, automatic observation, database
execution, or environment propagation. Those require runtime support.

## Gesture and view markers

The parser accepts the @ marker before a function call:

    let clickable = @tap(button("Save"), "save")
    let draggable = @drag(clickable, "move")
    let zoomable = @magnify(draggable, "zoom")
    let pressable = @hold(zoomable, "longPress")
    let root = @view(pressable)

The marker resolves to the corresponding SwanUI function (tap, drag, magnify,
hold, or view). These are declarative event descriptors, not native input
callbacks yet.

## Runtime boundary

SwanUI currently constructs a portable view tree. It does **not** create
windows or render pixels. A native runtime still needs to provide:

1. Platform window and application lifecycle.
2. Layout measurement and constraint resolution.
3. Text shaping, image decoding, vector drawing, and compositing.
4. Input dispatch, focus, accessibility, and gesture recognition.
5. Reactive state updates, binding propagation, and animation scheduling.

The library intentionally keeps those responsibilities out of the view
description API so the same SwanUI tree can later target multiple renderers.
