from std import sort, search

fn is_sorted(values Array<Int>) -> Bool
    var index Int = 1
    while index < len(values)
        if values[index - 1] > values[index]
            return false
        index += 1
    return true

fn main() -> Int
    var values Array<Int> = [91, 7, 42, 3, 88, 16, 55, 1, 73, 29]
    sort.heap(values)
    if !is_sorted(values)
        return 1
    if values[0] != 1
        return 2
    if values[9] != 91
        return 3

    var automaticValues Array<Int> = [14, 2, 9, 1, 7, 3, 12, 5, 8, 4, 11, 6, 10, 13, 0, 15, -1, 16, 20]
    sort.heap(automaticValues)
    if !is_sorted(automaticValues)
        return 22
    sort.auto(automaticValues)
    if automaticValues[0] != -1
        return 23
    if !is_sorted(automaticValues)
        return 12

    var mergeValues Array<Int> = [9, -4, 7, 7, 0, -12, 3, 1, 99, -1]
    sort.merge(mergeValues)
    if !is_sorted(mergeValues)
        return 13
    if mergeValues[0] != -12
        return 14
    if mergeValues[9] != 99
        return 15

    var countingValues Array<Int> = [5, 2, 3, 5, 0, 2, 1, 3, 4]
    sort.counting(countingValues)
    if !is_sorted(countingValues)
        return 16

    var countingFallback Array<Int> = [-4000000000, 2, -1, 7000000000, 0]
    sort.counting(countingFallback)
    if !is_sorted(countingFallback)
        return 19

    var radixValues Array<Int> = [9223372036854775807, -1, 0, -9223372036854775807, 42, -42, 1, -9223372036854775807, 9223372036854775806]
    sort.radix(radixValues)
    if !is_sorted(radixValues)
        return 17

    var duplicateValues Array<Int> = [4, 4, 4, 4, 4]
    sort.merge(duplicateValues)
    if !is_sorted(duplicateValues)
        return 18

    var quickValues Array<Int> = [8, 3, 7, 4, 9, 2, 6, 5, 1]
    sort.quick(quickValues)
    if !is_sorted(quickValues)
        return 4

    var quickReverse Array<Int> = [20, 19, 18, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1]
    sort.quick(quickReverse)
    if !is_sorted(quickReverse)
        return 20

    var quickDuplicates Array<Int> = [7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7]
    sort.quick(quickDuplicates)
    if !is_sorted(quickDuplicates)
        return 21

    var insertionValues Array<Int> = [5, 4, 3, 2, 1]
    sort.insertion(insertionValues)
    if !is_sorted(insertionValues)
        return 5

    var bubbleValues Array<Int> = [5, 1, 4, 2, 8]
    sort.bubble(bubbleValues)
    if !is_sorted(bubbleValues)
        return 6

    var selectionValues Array<Int> = [64, 25, 12, 22, 11]
    sort.selection(selectionValues)
    if !is_sorted(selectionValues)
        return 7

    var combValues Array<Int> = [8, 4, 1, 56, 3, -44, 23, -6, 28, 0]
    sort.comb(combValues)
    if !is_sorted(combValues)
        return 8

    var shellValues Array<Int> = [12, 34, 54, 2, 3]
    sort.shell(shellValues)
    if !is_sorted(shellValues)
        return 9

    let found Int = search.binary(values, 42)
    if found < 0
        return 10
    if search.binary(values, 999) != -1
        return 11
    return 0
