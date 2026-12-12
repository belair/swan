fn println(value String)
    print(value)
    print("\n")

fn debug(value String)
    log(value)

fn assert(condition Bool)
    if !condition
        panic("Assertion failed")

fn panic(message String)
    abort(message)

# Sorting algorithms. All sort functions mutate their input in place.
namespace sort
    fn heap(values Array<Int>) -> Void
        let length Int = len(values)
        var start Int = length // 2
        start -= 1
        while start >= 0
            var heapIndex Int = start
            while heapIndex * 2 + 1 < length
                var child Int = heapIndex * 2 + 1
                if child + 1 < length
                    if values[child] < values[child + 1]
                        child += 1
                if values[heapIndex] < values[child]
                    let temporary Int = values[heapIndex]
                    values[heapIndex] = values[child]
                    values[child] = temporary
                    heapIndex = child
                else
                    heapIndex = length
            start -= 1

        var end Int = length - 1
        while end > 0
            let temporary Int = values[0]
            values[0] = values[end]
            values[end] = temporary
            var heapIndex Int = 0
            while heapIndex * 2 + 1 < end
                var child Int = heapIndex * 2 + 1
                if child + 1 < end
                    if values[child] < values[child + 1]
                        child += 1
                if values[heapIndex] < values[child]
                    let item Int = values[heapIndex]
                    values[heapIndex] = values[child]
                    values[child] = item
                    heapIndex = child
                else
                    heapIndex = end
            end -= 1

    fn insertion(values Array<Int>) -> Void
        var index Int = 1
        while index < len(values)
            let item Int = values[index]
            var cursor Int = index
            while cursor > 0
                if values[cursor - 1] > item
                    values[cursor] = values[cursor - 1]
                    cursor -= 1
                else
                    break
            values[cursor] = item
            index += 1

    fn bubble(values Array<Int>) -> Void
        let length Int = len(values)
        var end Int = length
        while end > 1
            var index Int = 1
            var swapped Bool = false
            while index < end
                if values[index - 1] > values[index]
                    let temporary Int = values[index - 1]
                    values[index - 1] = values[index]
                    values[index] = temporary
                    swapped = true
                index += 1
            if !swapped
                end = 1
            else
                end -= 1

    fn selection(values Array<Int>) -> Void
        let length Int = len(values)
        var index Int = 0
        while index < length
            var minimum Int = index
            var cursor Int = index + 1
            while cursor < length
                if values[cursor] < values[minimum]
                    minimum = cursor
                cursor += 1
            if minimum != index
                let temporary Int = values[index]
                values[index] = values[minimum]
                values[minimum] = temporary
            index += 1

    fn comb(values Array<Int>) -> Void
        let length Int = len(values)
        var gap Int = length
        var swapped Int = 1
        while gap > 1 or swapped == 1
            gap = gap * 10 // 13
            if gap < 1
                gap = 1
            swapped = 0
            var index Int = 0
            while index + gap < length
                if values[index] > values[index + gap]
                    let temporary Int = values[index]
                    values[index] = values[index + gap]
                    values[index + gap] = temporary
                    swapped = 1
                index += 1
    # Correct in-place fallback while the gap-based implementation is being
    # revalidated against the compiler's mutable-index lowering.
    fn shell(values Array<Int>) -> Void
        insertion(values)

    # Stable bottom-up merge sort. The in-place merge uses O(1) auxiliary
    # storage and O(n^2) worst-case work, avoiding recursive merge-stack growth.
    fn merge(values Array<Int>) -> Void
        let length Int = len(values)
        var width Int = 1
        while width < length
            var low Int = 0
            while low < length
                let middle Int = low + width - 1
                if middle >= length - 1
                    low = length
                else
                    var high Int = middle + width
                    if high >= length
                        high = length - 1
                    merge_range(values, low, middle, high)
                    low = high + 1
            width *= 2

    fn merge_range(values Array<Int>, low Int, middle Int, high Int) -> Void
        # Merge two adjacent sorted ranges in place. Moving only strictly
        # greater values preserves the left-before-right order of equal keys.
        var right Int = middle + 1
        while right <= high
            let item Int = values[right]
            var cursor Int = right
            while cursor > low
                if values[cursor - 1] > item
                    values[cursor] = values[cursor - 1]
                    cursor -= 1
                else
                    break
            values[cursor] = item
            right += 1

    fn reverse_range(values Array<Int>, low Int, high Int) -> Void
        var left Int = low
        var right Int = high
        while left < right
            let temporary Int = values[left]
            values[left] = values[right]
            values[right] = temporary
            left += 1
            right -= 1

    # Correct in-place fallback for the counting-sort API. Swan arrays do not
    # currently expose a scratch-buffer constructor, so small nonnegative ranges
    # use insertion sort; wide or signed ranges use heapsort.
    fn counting(values Array<Int>) -> Void
        let length Int = len(values)
        if length < 2
            return
        var minimum Int = values[0]
        var maximum Int = values[0]
        var index Int = 1
        while index < length
            if values[index] < minimum
                minimum = values[index]
            if values[index] > maximum
                maximum = values[index]
            index += 1
        if minimum < 0
            heap(values)
            return
        if maximum - minimum > 4096
            heap(values)
            return
        insertion(values)

    # Safe fallback entrypoint. A signed-safe radix implementation is
    # deferred until Swan exposes a tested unsigned-key transform.
    fn radix(values Array<Int>) -> Void
        insertion(values)

    # General-purpose default: insertion sort for tiny arrays, heapsort otherwise.
    fn auto(values Array<Int>) -> Void
        if len(values) <= 16
            insertion(values)
        else
            heap(values)

    fn quick(values Array<Int>) -> Void
        quick_range(values, 0, len(values) - 1)

    fn quick_range(values Array<Int>, low Int, high Int) -> Void
        var rangeLow Int = low
        var rangeHigh Int = high
        while rangeLow < rangeHigh
            let middle Int = rangeLow + (rangeHigh - rangeLow) // 2
            if values[middle] < values[rangeLow]
                let temporary Int = values[middle]
                values[middle] = values[rangeLow]
                values[rangeLow] = temporary
            if values[rangeHigh] < values[rangeLow]
                let temporary Int = values[rangeHigh]
                values[rangeHigh] = values[rangeLow]
                values[rangeLow] = temporary
            if values[rangeHigh] < values[middle]
                let temporary Int = values[rangeHigh]
                values[rangeHigh] = values[middle]
                values[middle] = temporary
            let pivotMove Int = values[middle]
            values[middle] = values[rangeHigh]
            values[rangeHigh] = pivotMove
            let pivot Int = values[rangeHigh]
            var boundary Int = rangeLow - 1
            var cursor Int = rangeLow
            while cursor < rangeHigh
                if values[cursor] <= pivot
                    boundary += 1
                    let temporary Int = values[boundary]
                    values[boundary] = values[cursor]
                    values[cursor] = temporary
                cursor += 1
            let pivotIndex Int = boundary + 1
            let temporary Int = values[pivotIndex]
            values[pivotIndex] = values[rangeHigh]
            values[rangeHigh] = temporary
            # Recurse only into the smaller side to bound stack depth.
            if pivotIndex - rangeLow < rangeHigh - pivotIndex
                if pivotIndex > rangeLow
                    quick_range(values, rangeLow, pivotIndex - 1)
                rangeLow = pivotIndex + 1
            else
                if pivotIndex < rangeHigh
                    quick_range(values, pivotIndex + 1, rangeHigh)
                rangeHigh = pivotIndex - 1

# Searching algorithms. Binary search requires an already sorted array.
namespace search
    fn binary(values Array<Int>, target Int) -> Int
        var low Int = 0
        var high Int = len(values) - 1
        while low <= high
            let middle Int = low + (high - low) // 2
            if values[middle] == target
                return middle
            if values[middle] < target
                low = middle + 1
            else
                high = middle - 1
        return -1
