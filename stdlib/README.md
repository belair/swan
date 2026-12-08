# Swan standard library

## Sorting

Import the sorting function into the current scope:

```swan
from std import sort

fn main()
    var values Array<Int> = [9, 2, 7, 1, 5]
    sort(values)
```

`sort` accepts `Array<T>` where `T` satisfies `Comparable`. It sorts the
provided array in place and returns no value. The implementation is heapsort:
O(n log n) worst-case time, O(1) auxiliary storage, and it is not stable.

The input array is mutated; callers do not need to assign a returned array.
