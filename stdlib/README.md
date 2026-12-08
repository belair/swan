# Swan standard library

## Sorting and searching

Import the algorithm namespaces:

```swan
from std import sort
from std import search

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
| `sort.merge` | In-place merge sort | O(n²) worst-case due to allocation-free rotation merge; O(1) auxiliary storage |
| `sort.counting` | Counting sort | O(n × key-range); O(1) auxiliary storage; best for narrow integer ranges |
| `sort.radix` | Binary MSD radix sort | 64 bit passes for signed 64-bit integers; in-place partitioning |
| `sort.auto` | Adaptive dispatch | Insertion sort for up to 16 elements; heapsort otherwise |

`search.binary(values, target)` returns the matching index or `-1`. The
array must already be sorted using the same ordering.

Educational algorithms such as bubble, selection, and comb are provided for
explicit use; they are not selected automatically. `sort.auto` uses insertion sort for arrays of up to 16 elements and heapsort otherwise. It does not yet inspect element distribution or runtime type metadata. `sort.counting` is intended only for a narrow key range; its allocation-free implementation scans the input once per key. `sort.merge` favors bounded memory over asymptotic merge speed and is not a high-performance merge sort.
