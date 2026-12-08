# Swan standard library

## Sorting and searching

Import the algorithm namespaces:

```swan
from std import sort, search

var values Array<Int> = [9, 2, 7, 1, 5]
sort.heap(values)
let index Int = search.binary(values, 7)
```

All `sort.*` functions mutate the supplied array in place and return no
value. The current implementation accepts `Array<Int>` with signed 64-bit integer semantics; generic Comparable support is not yet implemented.

| Function | Algorithm | Complexity / behavior |
|---|---|---|
| `sort.heap` | Heapsort | O(n log n) worst case; O(1) auxiliary space |
| `sort.quick` | Quicksort | O(n log n) average; O(n²) worst case; recursive |
| `sort.insertion` | Insertion sort | O(n²); efficient for small or nearly sorted inputs |
| `sort.bubble` | Bubble sort | O(n²); exits early when already sorted |
| `sort.selection` | Selection sort | O(n²); at most O(n) swaps |
| `sort.comb` | Comb sort | O(n²) worst case; often improves on bubble sort |
| `sort.shell` | Shell sort | Gap-based insertion sort; complexity depends on gap sequence |
| `sort.merge` | In-place merge sort | O(n log² n) worst-case; stable binary-cut rotation merge; O(1) auxiliary storage |
| `sort.counting` | Counting sort | O(n × key-range) for nonnegative ranges up to 4096; falls back to heapsort otherwise |
| `sort.radix` | Binary LSD radix sort | 63 stable binary digit passes plus sign handling; O(64n²) worst-case rotations and O(1) auxiliary storage |
| `sort.auto` | Adaptive dispatch | Insertion sort for up to 16 elements; heapsort otherwise |

`search.binary(values, target)` returns the matching index or `-1`. The
array must already be sorted using the same ordering.

Educational algorithms such as bubble, selection, and comb are provided for
explicit use; they are not selected automatically. Bogo sort is intentionally
excluded because its expected runtime is factorial and it has no useful
production use. `sort.auto` uses insertion sort for arrays of up to 16 elements and heapsort otherwise. It does not yet inspect element distribution or runtime type metadata. `sort.counting` uses counting only for nonnegative keys with a range of at most 4096; it falls back to heapsort for negative keys or wider ranges to avoid overflow and pathological runtimes. `sort.merge` is stable and uses binary cuts plus in-place rotations to avoid temporary buffers; its O(n log² n) worst-case bound is slower than buffered O(n log n) merge sort.

## SwanUI

Import declarative UI components and modifiers from SwanUI:

    from swanui import View, State, Binding, ObservedObject, Environment, Query, Bindable, Event, makeView, text, button, list, navigationstack, scrollview, textfield, menu, canvas, padding, frame, imageid, background, font, color, animation, sheet, state, binding, observedobject, environment, query, bindable, event, vstack, hstack, grid, geometryreader, layout, circle, path, lineargradient, view, tap, drag, magnify, hold

    fn main()
        let content = vstack([text("Hello"), button("Continue")])
        let screen = background(padding(content, 16.0), "#202124")

See [SwanUI documentation](SWANUI.md) for the full component, layout,
state-descriptor, and gesture API. SwanUI currently constructs a portable
view tree; native rendering and reactive runtime services are separate work.
